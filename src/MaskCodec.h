#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace cat {
using Byte = std::uint8_t;
using Word = std::uint32_t;

namespace mask {
// Byte-oriented range Asymmetric Numeral Systems (rANS). Each clip has
// independent state. The read-only probability tables are shared by all clips.
constexpr Word bits = 12, scale = 1u << bits, lower = 1u << 23;
constexpr Word symbols = 512, contexts = 90;

// Fold dark and light edges onto the same distribution. The upper pixel
// helps distinguish the silhouette boundary from a flat run.
struct ContextMap {
    Byte left[128]{}, above[256]{};
    constexpr ContextMap() {
        for (int x = 0; x < 128; ++x)
            left[x] = x == 0 ? 0 : x <= 4 ? 5 : x <= 32 ? 10 : x <= 95 ? 15 : 20;
        for (int y = 0; y < 256; ++y)
            above[y] = y == 0 ? 0 : y <= 5 ? 1 : y < 250 ? 2 : y < 255 ? 3 : 4;
    }
};

inline Word context(Byte left, Byte above, bool afterRun, Byte previous) {
    static constexpr ContextMap map{};
    const Word edge = previous == 0 ? 0 : previous < 128 ? 30 : 60;
    return edge + (afterRun ? 25 : map.left[left]) + map.above[above];
}

struct Slot {
    std::uint16_t symbol, frequency, offset;
};

class Decoder {
    std::vector<Slot> table;

public:
    template<class ReadByte>
    explicit Decoder(ReadByte read) : table(contexts * scale) {
        for (Word c = 0; c < contexts; ++c) {
            Word start = 0;
            for (Word s = 0; s < symbols && start < scale; ++s) {
                Word freq = read();
                // 192..255 skip 1..64 unused symbols. Other frequencies
                // occupy one or two bytes, depending on their magnitude.
                if (freq >= 192) {
                    s += freq - 192;
                    continue;
                }
                if (freq >= 128) freq = (freq & 63) + (Word(read()) << 6);
                if (freq > scale - start) throw std::runtime_error("Invalid alpha frequencies");
                for (Word i = 0; i < freq; ++i)
                    table[c * scale + start + i] = {std::uint16_t(s), std::uint16_t(freq), std::uint16_t(i)};
                start += freq;
            }
            if (start != scale) throw std::runtime_error("Incomplete alpha table");
        }
    }

    void decode(const Byte* data, size_t bytes, Byte* output, size_t size, size_t width) const {
        if (bytes < sizeof(Word)) throw std::runtime_error("Missing alpha stream");
        const Byte* end = data + bytes;
        Word state;
        std::memcpy(&state, data, sizeof state);
        data += sizeof state;
        if (state < lower || state >= lower * 256u) throw std::runtime_error("Invalid initial state");
        Byte left = 0;
        bool run = false;
        for (size_t i = 0; i < size;) {
            const Byte flip = left >= 128 ? 255 : 0;
            const Byte above = i >= width ? output[i - width] : 0;
            const Byte previous = i >= 2 ? output[i - 2] : flip;
            const auto c = context(left ^ flip, above ^ flip, run, previous ^ flip);
            const Slot item = table[c * scale + (state & (scale - 1))];
            state = item.frequency * (state >> bits) + item.offset;
            while (state < lower) {
                if (data == end) throw std::runtime_error("Truncated alpha stream");
                state = (state << 8) | *data++;
            }
            run = item.symbol >= 256;
            if (run) {
                const size_t count = item.symbol - 256 + 3;
                if (count > size - i) throw std::runtime_error("Invalid alpha run");
                std::memset(output + i, flip, count);
                left = flip;
                i += count;
            } else {
                left = Byte(item.symbol ^ flip);
                output[i++] = left;
            }
        }
        if (data != end || state != lower) throw std::runtime_error("Invalid final alpha state");
    }
};
} // namespace mask
} // namespace cat
