#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <system_error>
#include "Animation.h"
#include "MaskEncoder.h"

using Microsoft::WRL::ComPtr;
using namespace cat;

namespace {
void check(HRESULT hr) {
    if (FAILED(hr)) throw std::system_error(int(hr), std::system_category(), "GIF decoder");
}

UINT metadata(IWICMetadataQueryReader* reader, const wchar_t* name, UINT fallback = 0) {
    PROPVARIANT value{};
    const HRESULT hr = reader->GetMetadataByName(name, &value);
    if (hr == WINCODEC_ERR_PROPERTYNOTFOUND || hr == WINCODEC_ERR_PROPERTYNOTSUPPORTED)
        return fallback;
    check(hr);
    UINT result = fallback;
    if (value.vt == VT_UI2) result = value.uiVal;
    if (value.vt == VT_UI1) result = value.bVal;
    if (value.vt == VT_BOOL) result = value.boolVal != VARIANT_FALSE;
    PropVariantClear(&value);
    return result;
}

void writeWord(std::ofstream& out, Word n) {
    out.write(reinterpret_cast<const char*>(&n), sizeof n);
}

struct Source {
    Word width;
    std::vector<Word> delays;
    std::vector<Byte> masks;
};

Source loadGif(IWICImagingFactory* factory, const wchar_t* path,
               size_t& remainingMasks, size_t& remainingPixels) {
    ComPtr<IWICStream> stream;
    check(factory->CreateStream(&stream));
    check(stream->InitializeFromFilename(path, GENERIC_READ));
    STATSTG stat{};
    check(stream->Stat(&stat, STATFLAG_NONAME));
    if (stat.cbSize.QuadPart > maxClipBytes) throw std::runtime_error("GIF file too large");
    ComPtr<IWICBitmapDecoder> gif;
    check(CoCreateInstance(CLSID_WICGifDecoder, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(&gif)));
    check(gif->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand));
    ComPtr<IWICMetadataQueryReader> header;
    check(gif->GetMetadataQueryReader(&header));
    const UINT w = metadata(header.Get(), L"/logscrdesc/Width");
    const UINT h = metadata(header.Get(), L"/logscrdesc/Height");
    UINT frames;
    check(gif->GetFrameCount(&frames));
    if (!w || !h || w > maxDimension || h > maxDimension ||
        size_t(w) * h > (16u << 20) || frames > remainingPixels / w / h)
        throw std::runtime_error("Unsupported GIF dimensions");
    const int width = scaledWidth(w, h, maskHeight);
    const size_t bytes = maskBytes(width, frames, remainingMasks);
    remainingMasks -= bytes;
    remainingPixels -= size_t(w) * h * frames;
    std::wcout << std::filesystem::path(path).filename().wstring() << L"  "
               << w << L"x" << h << L" -> " << width << L"x" << maskHeight
               << L"  (" << frames << L" frames)" << std::endl;
    Resizer resize(w, h, width, maskHeight);
    std::vector<Byte> canvas(size_t(w) * h), saved, indices;
    const size_t maskSize = size_t(width) * maskHeight;
    Source source{Word(width), {}, std::vector<Byte>(bytes)};
    for (UINT i = 0; i < frames; ++i) {
        ComPtr<IWICBitmapFrameDecode> frame;
        check(gif->GetFrame(i, &frame));
        ComPtr<IWICMetadataQueryReader> reader;
        check(frame->GetMetadataQueryReader(&reader));
        auto field = [&](const wchar_t* key) { return metadata(reader.Get(), key); };
        const UINT x = field(L"/imgdesc/Left"), y = field(L"/imgdesc/Top");
        const UINT disposal = field(L"/grctlext/Disposal");
        const UINT transparent = field(L"/grctlext/TransparencyFlag")
            ? field(L"/grctlext/TransparentColorIndex") : 256;
        const UINT delay = field(L"/grctlext/Delay");
        source.delays.push_back(delay ? delay * 10 : 100);

        UINT fw, fh;
        check(frame->GetSize(&fw, &fh));
        WICPixelFormatGUID format;
        check(frame->GetPixelFormat(&format));
        if (format != GUID_WICPixelFormat8bppIndexed || !fw || !fh || x >= w || y >= h ||
            fw > w - x || fh > h - y) throw std::runtime_error("Invalid GIF rectangle or format");

        ComPtr<IWICPalette> palette;
        check(factory->CreatePalette(&palette));
        check(frame->CopyPalette(palette.Get()));
        WICColor colors[256];
        UINT count;
        check(palette->GetColors(256, colors, &count));
        if (!count || count > 256) throw std::runtime_error("Invalid GIF palette");
        Byte alpha[256]{};
        for (UINT k = 0; k < count; ++k) {
            const auto color = colors[k];
            alpha[k] = maskValue(Byte(color >> 16), Byte(color >> 8), Byte(color));
        }
        indices.resize(fw * fh);
        check(frame->CopyPixels(nullptr, fw, fw * fh, indices.data()));

        // GIF pixels replace or preserve a pixel, so binary classification
        // commutes with composing the original-resolution indexed frames.
        if (disposal == 3) saved = canvas;
        for (UINT row = 0; row < fh; ++row) {
            Byte* dest = canvas.data() + (y + row) * w + x;
            for (UINT col = 0; col < fw; ++col) {
                const Byte k = indices[row * fw + col];
                if (k == transparent) continue;
                if (k >= count) throw std::runtime_error("Invalid GIF palette index");
                dest[col] = alpha[k];
            }
        }
        resize.apply(canvas.data(), source.masks.data() + i * maskSize);
        if (disposal == 3) canvas.swap(saved);
        if (disposal == 2) {
            for (UINT row = 0; row < fh; ++row)
                std::fill_n(canvas.data() + (y + row) * w + x, fw, Byte(0));
        }
    }
    return source;
}

void run(int argc, wchar_t** argv) {
    if (argc < 6 || argc - 1 > int(maxClips))
        throw std::runtime_error("Expected 5 to 256 GIFs");
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(&factory)));
    std::vector<Source> sources;
    mask::Encoder encoder;
    size_t remainingMasks = maxLibraryBytes;
    size_t remainingPixels = size_t(1) << 31;
    for (int i = 1; i < argc; ++i) {
        auto& src = sources.emplace_back(loadGif(factory.Get(), argv[i], remainingMasks, remainingPixels));
        encoder.train(src.masks, src.width);
    }
    std::stringstream tables;
    encoder.writeTables(tables);
    tables.exceptions(std::ios::failbit | std::ios::badbit);
    mask::Decoder verify([&] { return Byte(tables.get()); });
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open("cats.bin", std::ios::binary);
    writeWord(out, packMagic);
    writeWord(out, argc - 1);
    out << tables.str();
    for (const auto& src : sources) {
        const auto& delays = src.delays;
        const bool fixed = std::all_of(delays.begin(), delays.end(),
                                       [&](Word t) { return t == delays.front(); });
        writeWord(out, src.width);
        writeWord(out, Word(delays.size()) | (fixed ? 0x80000000u : 0));
        if (fixed) writeWord(out, delays.front());
        else for (Word t : delays) writeWord(out, t);
        const auto packed = encoder.encode(src.masks, src.width);
        if (packed.size() > UINT32_MAX) throw std::runtime_error("Clip too large");
        std::vector<Byte> roundTrip(src.masks.size());
        verify.decode(packed.data(), packed.size(), roundTrip.data(), roundTrip.size(), src.width);
        if (roundTrip != src.masks) throw std::runtime_error("Alpha verification failed");
        writeWord(out, Word(packed.size()));
        out.write(reinterpret_cast<const char*>(packed.data()), packed.size());
    }
    out.close();
    std::ofstream rc;
    rc.exceptions(std::ios::badbit | std::ios::failbit);
    rc.open("cats.rc");
    rc << resourceId << " RCDATA \"cats.bin\"\n";
    rc.close();
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32))
            throw std::runtime_error("Cannot restrict DLL search");
        check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
        run(argc, argv);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << std::endl;
        return 1;
    }
}
