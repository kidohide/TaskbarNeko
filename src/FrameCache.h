#pragma once

#include "Resources.h"
#include "CatColor.h"
#include <optional>

namespace cat {
// Each clip gets its own DIB on first use at the current size.
// The maximum width is shared so switches never move or resize the window.
class FrameCache {
    HDC dc = nullptr;
    HGDIOBJ original = nullptr;
    HBITMAP active = nullptr;
    SIZE size{};
    struct Bitmap {
        HBITMAP handle = nullptr;
        Word* pixels = nullptr;
        size_t count = 0;

        void tint(CatColor color) const {
            // ULW_ALPHA expects premultiplied BGRA. White has B=G=R=A,
            // including partially covered edge pixels and transparent padding.
            const Word factor = color == CatColor::white ? 0x01010101u : 0x01000000u;
            for (size_t i = 0; i < count; ++i)
                pixels[i] = (pixels[i] >> 24) * factor;
        }
    };
    CatColor color = CatColor::black;
    std::vector<Bitmap> bitmaps;
    std::optional<Resizer> resize;
    int sourceWidth = 0;
    int widthBasis = 0;
    static constexpr size_t maxPixels = (256u << 20) / sizeof(Word);
    size_t cachedPixels = 0;

    void releaseBitmaps() {
        if (original) SelectObject(dc, original);
        active = nullptr;
        for (auto& bitmap : bitmaps) {
            if (bitmap.handle) DeleteObject(bitmap.handle);
            bitmap = {};
        }
        cachedPixels = 0;
    }

    void clear() {
        releaseBitmaps();
        bitmaps.clear();
        resize.reset();
        sourceWidth = 0;
    }

    Bitmap render(const Clip& clip) {
        const int width = size.cx, height = size.cy;
        const auto frames = clip.delayMs.size();
        if (!frames || frames > maxPixels / width / height)
            throw std::runtime_error("Animation cache too large");

        // A width rounded through the integer height can be off by a pixel.
        // Scale directly to the requested width when the taskbar is vertical.
        const int w = widthBasis ? scaledWidth(clip.width, widthBasis, width)
                                 : scaledWidth(clip.width, maskHeight, height);
        if (w > width) throw std::runtime_error("Invalid animation layout");
        if (sourceWidth != clip.width) {
            resize.emplace(clip.width, maskHeight, w, height);
            sourceWidth = clip.width;
        }
        // Release the 128px source as soon as this clip's DIB is ready.
        std::vector<Byte> scratch;
        const auto masks = clip.masks(scratch);
        BITMAPINFO info{};
        auto& header = info.bmiHeader;
        header.biSize = sizeof(header);
        header.biWidth = width;
        header.biHeight = -LONG(height * frames);
        header.biPlanes = 1;
        header.biBitCount = 32;
        header.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bitmap || !bits) {
            if (bitmap) DeleteObject(bitmap);
            throw std::runtime_error("Cannot allocate bitmap");
        }

        auto pixels = static_cast<Word*>(bits);
        if (w != width) std::fill_n(pixels, size_t(width) * height * frames, 0u);
        const auto offset = (width - w) / 2;
        for (size_t f = 0; f < frames; ++f) {
            resize->applyDib(masks + f * clip.width * maskHeight, pixels + offset, width);
            pixels += size_t(width) * height;
        }
        Bitmap result{bitmap, static_cast<Word*>(bits), size_t(width) * height * frames};
        if (color == CatColor::white) result.tint(color);
        return result;
    }

public:
    FrameCache() = default;
    FrameCache(const FrameCache&) = delete;
    FrameCache& operator=(const FrameCache&) = delete;
    ~FrameCache() {
        clear();
        if (dc) DeleteDC(dc);
    }

    SIZE dimensions() const { return size; }
    CatColor currentColor() const { return color; }

    void setColor(CatColor next) {
        if (color == next) return;
        color = next;
        if (!active) return;
        GdiFlush(); // Finish any outstanding GDI reads before editing DIB memory.
        for (const auto& bitmap : bitmaps)
            if (bitmap.handle) bitmap.tint(color);
    }

    void prepare(const Library& clips, int extent, bool fitWidth = false) {
        if (clips.empty() || extent <= 0 || extent > maxDimension)
            throw std::runtime_error("Invalid taskbar image extent");
        int widest = 0;
        for (const auto& clip : clips) widest = std::max(widest, clip.width);
        const int basis = fitWidth ? widest : 0;
        const SIZE target = fitWidth ? SIZE{extent, scaledWidth(maskHeight, widest, extent)}
                                     : SIZE{scaledWidth(widest, maskHeight, extent), extent};
        if (size.cx == target.cx && size.cy == target.cy && widthBasis == basis &&
            bitmaps.size() == clips.size()) return;
        if (!dc) dc = CreateCompatibleDC(nullptr);
        if (!dc) throw std::runtime_error("Cannot create memory DC");
        clear();
        bitmaps.resize(clips.size());
        widthBasis = basis;
        size = target;
    }

    // The returned bitmap is owned by this cache until the next layout change.
    HBITMAP selectClip(const Library& clips, Word clip) {
        auto& bitmap = bitmaps[clip];
        if (!bitmap.handle) {
            // Evict on a cache miss only. Normal taskbar sizes keep all clips.
            if (clips[clip].delayMs.size() > (maxPixels - cachedPixels) / size.cx / size.cy)
                releaseBitmaps();
            bitmap = render(clips[clip]);
            cachedPixels += bitmap.count;
        }
        if (!bitmap.handle) throw std::runtime_error("Missing bitmap");
        if (active == bitmap.handle) return active;
        const auto previous = SelectObject(dc, bitmap.handle);
        if (!previous) throw std::runtime_error("Cannot select bitmap");
        if (!original) original = previous;
        active = bitmap.handle;
        return active;
    }

    bool draw(HWND window, const Library& clips, const Playback& player, POINT* placement) {
        selectClip(clips, player.clip);
        POINT source{0, LONG(player.frame) * size.cy};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        // Without an extent, ULW can report success but leave the previous
        // source rectangle on screen. Only the destination point is optional.
        SIZE extent = size;
        return UpdateLayeredWindow(window, nullptr, placement, &extent, dc, &source,
                                   0, &blend, ULW_ALPHA) != FALSE;
    }
};
} // namespace cat
