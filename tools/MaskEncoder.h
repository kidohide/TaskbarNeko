#pragma once

#include "MaskCodec.h"
#include <cmath>
#include <ostream>

namespace cat::mask {
// Only the build tool needs histograms and the reverse-order rANS encoder.
class Encoder {
    struct Bin {
        size_t count = 0;
        Word frequency = 0, start = 0;
    };
    std::vector<Bin> bins = std::vector<Bin>(contexts * symbols);

    template<class Emit>
    static void scan(const std::vector<Byte>& pixels, size_t width, Emit emit) {
        Byte left = 0;
        bool run = false;
        for (size_t i = 0; i < pixels.size();) {
            const Byte flip = left >= 128 ? 255 : 0;
            const Byte above = i >= width ? pixels[i - width] : 0;
            const Byte previous = i >= 2 ? pixels[i - 2] : flip;
            const auto c = context(left ^ flip, above ^ flip, run, previous ^ flip);
            left = pixels[i];
            size_t count = 0;
            const size_t limit = std::min<size_t>(258, pixels.size() - i);
            while (count < limit && pixels[i + count] == flip) ++count;
            run = count >= 3;
            const Word s = run ? 256 + Word(count) - 3 : Word(left ^ flip);
            emit(c * symbols + s);
            i += run ? count : 1;
        }
    }

public:
    void train(const std::vector<Byte>& pixels, size_t width) {
        scan(pixels, width, [&](Word index) { ++bins[index].count; });
    }

    void writeTables(std::ostream& out) {
        for (Word c = 0; c < contexts; ++c) {
            auto row = bins.data() + c * symbols;
            size_t total = 0;
            for (Word s = 0; s < symbols; ++s) total += row[s].count;
            if (!total) row[0].count = total = 1;
            // Normalize to exactly 2^bits slots. Reserve a slot for every
            // observed symbol, including rare antialiasing values.
            Word used = 0;
            double factor = double(scale) / total;
            for (int iter = 0; iter < 10; ++iter) {
                used = 0;
                for (Word s = 0; s < symbols; ++s) {
                    auto& b = row[s];
                    if (b.count) {
                        b.frequency = std::max(1u, Word(std::round(b.count * factor)));
                        used += b.frequency;
                    }
                }
                if (used == scale) break;
                factor *= double(scale) / used;
            }
            while (used != scale) {
                Bin* best = nullptr;
                double score = -1e30;
                for (Word s = 0; s < symbols; ++s) {
                    auto& b = row[s];
                    if (used > scale ? b.frequency <= 1 : !b.frequency) continue;
                    const double change = b.count * std::log1p((used < scale ? 1.0 : -1.0) / b.frequency);
                    if (change > score) { score = change; best = &b; }
                }
                if (used > scale) { --best->frequency; --used; }
                else { ++best->frequency; ++used; }
            }
            Word start = 0;
            for (Word s = 0; start < scale; ++s) {
                auto& b = row[s];
                b.start = start;
                const auto f = b.frequency;
                if (!f) {
                    Word skip = 1;
                    while (skip < 64 && s + skip < symbols && !row[s + skip].frequency) ++skip;
                    out.put(char(191 + skip));
                    s += skip - 1;
                    continue;
                }
                out.put(char(f < 128 ? f : (f & 63) | 128));
                if (f >= 128) out.put(char(f >> 6));
                start += f;
            }
        }
    }

    std::vector<Byte> encode(const std::vector<Byte>& pixels, size_t width) const {
        static_assert(contexts * symbols <= 65536);
        std::vector<std::uint16_t> indices;
        scan(pixels, width, [&](Word index) { indices.push_back(std::uint16_t(index)); });
        Word state = lower;
        std::vector<Byte> result;
        for (auto it = indices.rbegin(); it != indices.rend(); ++it) {
            const auto& bin = bins[*it];
            if (!bin.frequency) throw std::runtime_error("Missing alpha symbol");
            while (state >= ((lower >> bits) << 8) * bin.frequency) {
                result.push_back(Byte(state));
                state >>= 8;
            }
            state = (state / bin.frequency) * scale + state % bin.frequency + bin.start;
        }
        for (int shift = 24; shift >= 0; shift -= 8) result.push_back(Byte(state >> shift));
        std::reverse(result.begin(), result.end());
        return result;
    }
};
} // namespace cat::mask
