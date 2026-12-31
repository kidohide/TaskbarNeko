#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>
#include "MaskCodec.h"
#if defined(_M_X64)
#include <emmintrin.h>
#endif

namespace cat {
constexpr Word packMagic = 0x32544143; // CAT2
constexpr int maskHeight = 128;
constexpr int resourceId = 101;
constexpr Word firstRelax = 4;
constexpr Word maxClips = 256;
constexpr int maxDimension = 16384;
constexpr size_t maxClipBytes = 64u << 20;
constexpr size_t maxLibraryBytes = 128u << 20;

// Both the packer and the reader must accept the same CAT2 dimensions.
inline size_t maskBytes(Word width, Word frames, size_t remaining) {
    if (!width || width > maxDimension || !frames || frames > 65535 ||
        frames > std::min(remaining, maxClipBytes) / maskHeight / width)
        throw std::runtime_error("Animation exceeds mask budget");
    return size_t(width) * maskHeight * frames;
}

inline Byte maskValue(Byte r, Byte g, Byte b) {
    return 299 * r + 587 * g + 114 * b < 128000 ? 255 : 0;
}

inline int scaledWidth(int width, int height, int newHeight) {
    if (width <= 0 || height <= 0 || newHeight <= 0)
        throw std::runtime_error("Invalid image size");
    const double scaled = double(width) * newHeight / height;
    if (scaled >= maxDimension + 0.5) throw std::runtime_error("Image too wide");
    return std::max(1, static_cast<int>(std::lround(scaled)));
}

// Each output pixel integrates the Lanczos-3 kernel over the corresponding
// source footprint. Compile the tap lists once and reuse them for every frame.
class Resizer {
    struct Kernel {
        int first;
        std::vector<float> weights;
    };
    using Axis = std::vector<Kernel>;

    static double sinc(double x) {
        if (std::abs(x) < 1e-10) return 1;
        const double t = x * 3.14159265358979323846;
        return std::sin(t) / t;
    }

    static Axis weights(int source, int dest) {
        if (source < 1 || dest < 1 || source > maxDimension || dest > maxDimension)
            throw std::runtime_error("Unsupported resize dimensions");
        Axis result(dest);
        const double ratio = double(source) / dest;
        const double scale = std::max(1.0, ratio);
        for (int i = 0; i < dest; ++i) {
            const double center = (i + 0.5) * ratio - 0.5;
            const int lo = std::max(0, int(std::ceil(center - 3 * scale)));
            const int hi = std::min(source - 1, int(std::floor(center + 3 * scale)));
            result[i].first = lo;
            auto& taps = result[i].weights;
            taps.reserve(hi - lo + 1);
            double total = 0;
            for (int j = lo; j <= hi; ++j) {
                const double x = (j - center) / scale;
                const double w = sinc(x) * sinc(x / 3);
                total += w;
                taps.push_back(float(w));
            }
            for (auto& tap : taps) tap /= float(total);
        }
        return result;
    }

    int inputWidth, inputHeight, outputWidth, outputHeight;
    Axis horizontal, vertical;
    std::vector<float> buffer;
#if defined(_M_X64)
    std::vector<float> columns;

    // Independent lanes keep the original order of the Lanczos sums. The
    // source is expanded once per four rows, not once per overlapping tap.
    void horizontal4(const Byte* row, float* dst) {
        // A four-row strip in the transparent margin contributes nothing.
        const int length = 4 * inputWidth;
        const auto zero = _mm_setzero_si128();
        __m128i any = zero;
        for (int k = 0; k <= length - 16; k += 16)
            any = _mm_or_si128(any, _mm_loadu_si128(reinterpret_cast<const __m128i*>(row+k)));
        if (_mm_movemask_epi8(_mm_cmpeq_epi8(any, zero)) == 0xffff &&
            std::all_of(row + (length & ~15), row + length, [](Byte b) { return b == 0; })) {
            std::fill_n(dst, 4 * outputWidth, 0.0f);
            return;
        }
        int col = 0;
        for (; col + 4 <= inputWidth; col += 4) {
            const auto load = [&](int y) {
                return _mm_loadu_si32(row + y * inputWidth + col);
            };
            const auto ab = _mm_unpacklo_epi8(load(0), load(1));
            const auto cd = _mm_unpacklo_epi8(load(2), load(3));
            const auto block = _mm_unpacklo_epi16(ab, cd);
            const auto lo = _mm_unpacklo_epi8(block, zero);
            const auto hi = _mm_unpackhi_epi8(block, zero);
            float* out = columns.data() + 4 * col;
            _mm_storeu_ps(out,      _mm_cvtepi32_ps(_mm_unpacklo_epi16(lo, zero)));
            _mm_storeu_ps(out + 4,  _mm_cvtepi32_ps(_mm_unpackhi_epi16(lo, zero)));
            _mm_storeu_ps(out + 8,  _mm_cvtepi32_ps(_mm_unpacklo_epi16(hi, zero)));
            _mm_storeu_ps(out + 12, _mm_cvtepi32_ps(_mm_unpackhi_epi16(hi, zero)));
        }
        for (int x = col; x < inputWidth; ++x) {
            const auto v = _mm_setr_epi32(row[x], row[inputWidth+x],
                                          row[2*inputWidth+x], row[3*inputWidth+x]);
            _mm_storeu_ps(columns.data() + 4*x, _mm_cvtepi32_ps(v));
        }
        for (int x = 0; x < outputWidth; x += 4) {
            __m128 sums[4]{};
            const int count = std::min(4, outputWidth - x);
            for (int j = 0; j < count; ++j) {
                const auto& kernel = horizontal[x+j];
                const float* in = columns.data() + 4*kernel.first;
                __m128 sum = _mm_setzero_ps();
                for (float weight : kernel.weights) {
                    sum = _mm_add_ps(sum, _mm_mul_ps(_mm_loadu_ps(in), _mm_set1_ps(weight)));
                    in += 4;
                }
                sums[j] = sum;
            }
            _MM_TRANSPOSE4_PS(sums[0], sums[1], sums[2], sums[3]);
            for (int j = 0; j < 4; ++j) {
                float* out = dst + j*outputWidth + x;
                if (count == 4) _mm_storeu_ps(out, sums[j]);
                else std::memcpy(out, &sums[j], count * sizeof(float));
            }
        }
    }
#endif

    template<class Pixel>
    void filter(const Byte* source, Pixel* dest, int stride) {
        int row = 0;
#if defined(_M_X64)
        for (; row + 4 <= inputHeight; row += 4)
            horizontal4(source + row*inputWidth, buffer.data() + row*outputWidth);
#endif
        for (; row < inputHeight; ++row) {
            for (int x = 0; x < outputWidth; ++x) {
                const Byte* in = source + row*inputWidth + horizontal[x].first;
                float sum = 0;
                for (float w : horizontal[x].weights) sum += *in++ * w;
                buffer[row*outputWidth+x] = sum;
            }
        }
        for (int y = 0; y < outputHeight; ++y) {
            const auto& kernel = vertical[y];
            const float* base = buffer.data() + kernel.first*outputWidth;
            Pixel* out = dest + size_t(y)*stride;
            int x = 0;
#if defined(_M_X64)
            // Independent accumulators reuse each coefficient across 16 columns.
            for (; x + 16 <= outputWidth; x += 16) {
                __m128 sum0 = _mm_setzero_ps();
                __m128 sum1 = _mm_setzero_ps();
                __m128 sum2 = _mm_setzero_ps();
                __m128 sum3 = _mm_setzero_ps();
                int offset = x;
                for (float w : kernel.weights) {
                    const auto weight = _mm_set1_ps(w);
                    sum0 = _mm_add_ps(sum0, _mm_mul_ps(_mm_loadu_ps(base + offset), weight));
                    sum1 = _mm_add_ps(sum1, _mm_mul_ps(_mm_loadu_ps(base + offset + 4), weight));
                    sum2 = _mm_add_ps(sum2, _mm_mul_ps(_mm_loadu_ps(base + offset + 8), weight));
                    sum3 = _mm_add_ps(sum3, _mm_mul_ps(_mm_loadu_ps(base + offset + 12), weight));
                    offset += outputWidth;
                }
                const auto convert = [](__m128 sum) {
                    return _mm_cvttps_epi32(_mm_add_ps(sum, _mm_set1_ps(0.5f)));
                };
                const auto ab = _mm_packs_epi32(convert(sum0), convert(sum1));
                const auto cd = _mm_packs_epi32(convert(sum2), convert(sum3));
                const auto bytes = _mm_packus_epi16(ab, cd);
                if constexpr (std::is_same_v<Pixel, Word>) {
                    const auto zero = _mm_setzero_si128();
                    const auto first = _mm_unpacklo_epi8(zero, bytes);
                    const auto last = _mm_unpackhi_epi8(zero, bytes);
                    auto dest4 = reinterpret_cast<__m128i*>(out + x);
                    _mm_storeu_si128(dest4, _mm_unpacklo_epi16(zero, first));
                    _mm_storeu_si128(dest4+1, _mm_unpackhi_epi16(zero, first));
                    _mm_storeu_si128(dest4+2, _mm_unpacklo_epi16(zero, last));
                    _mm_storeu_si128(dest4+3, _mm_unpackhi_epi16(zero, last));
                } else {
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(out+x), bytes);
                }
            }
            for (; x + 4 <= outputWidth; x += 4) {
                __m128 sum = _mm_setzero_ps();
                int offset = x;
                for (float w : kernel.weights) {
                    sum = _mm_add_ps(sum, _mm_mul_ps(_mm_loadu_ps(base+offset), _mm_set1_ps(w)));
                    offset += outputWidth;
                }
                const auto rounded = _mm_cvttps_epi32(_mm_add_ps(sum, _mm_set1_ps(0.5f)));
                const auto words = _mm_packs_epi32(rounded, rounded);
                const auto bytes = _mm_packus_epi16(words, words);
                if constexpr (std::is_same_v<Pixel, Word>) {
                    const auto alpha = _mm_unpacklo_epi8(_mm_setzero_si128(), bytes);
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(out+x),
                                     _mm_unpacklo_epi16(_mm_setzero_si128(), alpha));
                } else {
                    const int packed = _mm_cvtsi128_si32(bytes);
                    std::memcpy(out+x, &packed, sizeof packed);
                }
            }
#endif
            for (; x < outputWidth; ++x) {
                float sum = 0;
                int offset = x;
                for (float w : kernel.weights) {
                    sum += base[offset] * w;
                    offset += outputWidth;
                }
                const auto alpha = Byte(std::clamp(sum + 0.5f, 0.0f, 255.0f));
                if constexpr (std::is_same_v<Pixel, Word>) out[x] = Word(alpha) << 24;
                else out[x] = alpha;
            }
        }
    }

public:
    Resizer(int sw, int sh, int dw, int dh)
        : inputWidth(sw), inputHeight(sh), outputWidth(dw), outputHeight(dh),
          horizontal(weights(sw, dw)), vertical(weights(sh, dh)), buffer(size_t(dw) * sh) {
#if defined(_M_X64)
        columns.resize(size_t(sw)*4);
#endif
    }

    void apply(const Byte* source, Byte* dest) {
        filter(source, dest, outputWidth);
    }

    void applyDib(const Byte* source, Word* dest, int stride) {
        if (stride < outputWidth) throw std::runtime_error("Invalid DIB stride");
        filter(source, dest, stride);
    }
};

struct Clip {
    int width;
    std::vector<Word> delayMs;
    const Byte* data;
    size_t bytes = 0;
    std::shared_ptr<const mask::Decoder> decoder{};

    const Byte* masks(std::vector<Byte>& scratch) const {
        if (!decoder) return data;
        scratch.resize(size_t(width) * maskHeight * delayMs.size());
        decoder->decode(data, bytes, scratch.data(), scratch.size(), width);
        return scratch.data();
    }
};
using Library = std::vector<Clip>;

inline Library readPack(const Byte* data, size_t remaining) {
    auto take = [&](size_t bytes) {
        if (bytes > remaining) throw std::runtime_error("Truncated animation pack");
        const auto p = data;
        data += bytes;
        remaining -= bytes;
        return p;
    };
    auto read = [&]() {
        Word n;
        std::memcpy(&n, take(sizeof n), sizeof n);
        return n;
    };
    if (read() != packMagic) throw std::runtime_error("Unknown animation pack");
    const Word count = read();
    if (count <= firstRelax || count > maxClips) throw std::runtime_error("Invalid animation count");
    size_t remainingMasks = maxLibraryBytes;
    auto decoder = std::make_shared<mask::Decoder>([&] { return *take(1); });
    Library clips;
    for (Word i = 0; i < count; ++i) {
        const Word width = read(), timing = read();
        const Word frames = timing & 0x7fffffffu;
        remainingMasks -= maskBytes(width, frames, remainingMasks);
        Clip clip{int(width), {}, nullptr};
        const bool fixed = (timing >> 31) != 0;
        for (Word j = 0; j < (fixed ? 1u : frames); ++j) {
            Word delay = read();
            if (!delay || delay > 655350) throw std::runtime_error("Invalid GIF delay");
            clip.delayMs.push_back(delay);
        }
        if (fixed) clip.delayMs.resize(frames, clip.delayMs.front());
        clip.bytes = read();
        if (clip.bytes < sizeof(Word)) throw std::runtime_error("Missing alpha stream");
        clip.data = take(clip.bytes);
        clip.decoder = decoder;
        clips.push_back(std::move(clip));
    }
    if (remaining) throw std::runtime_error("Unexpected animation data");
    return clips;
}

constexpr double cpuBounds[firstRelax + 1] = {10, 30, 50, 80, 100};

inline Word activity(double percent) {
    for (Word i = firstRelax; i > 0; --i)
        if (percent >= cpuBounds[i - 1]) return i - 1;
    return firstRelax;
}

struct Playback {
    Word clip;
    size_t frame = 0;

    std::chrono::duration<double, std::milli> frameDuration(const Library& clips, double percent) const {
        const auto base = std::chrono::milliseconds(clips[clip].delayMs[frame]);
        if (clip >= firstRelax) return base;

        // The playing clip can lag behind the CPU band until its loop ends.
        const double low = cpuBounds[clip], high = cpuBounds[clip + 1];
        const double progress = std::clamp((percent - low) / (high - low), 0.0, 1.0);
        const double boost = clip < 2 ? 0.15 : 0.10;
        return base / (1.0 + boost * progress);
    }

    template<class PickRelax>
    void advance(const Library& clips, double percent, PickRelax pickRelax) {
        if (++frame < clips[clip].delayMs.size()) return;
        frame = 0;
        const Word next = activity(percent);
        clip = next == firstRelax ? pickRelax(clip) : next;
    }
};
} // namespace cat
