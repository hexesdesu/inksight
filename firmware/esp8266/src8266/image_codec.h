#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Portable decoder, shared with the native tests. No Arduino or frame allocation.
namespace image {
constexpr unsigned Width = 400, Height = 300, PlaneRowBytes = Width / 8;
constexpr size_t RawBytes = size_t(Width) * Height / 4;
enum Color : uint8_t { Black = 0, White = 1, Yellow = 2, Red = 3 };
struct Source {
    virtual size_t size() = 0;
    virtual bool readAt(size_t offset, uint8_t *out, size_t length) = 0;
    virtual ~Source() = default;
};
struct Info {
    bool raw = false, topDown = false;
    uint16_t bits = 0, paletteCount = 0;
    uint32_t offset = 0, stride = 0;
    uint8_t palette[256] = {};
};
inline uint16_t u16(const uint8_t *b) { return uint16_t(b[0]) | uint16_t(b[1]) << 8; }
inline uint32_t u32(const uint8_t *b) {
    return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
}
inline uint8_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    // Map a red (or yellow) accent into the physical panel's red channel.
    if (r > 100 && int(r) > int(b) * 3 / 2 && (int(r) > int(g) * 3 / 2 || g > 100)) return Red;
    return (unsigned(r) * 299 + unsigned(g) * 587 + unsigned(b) * 114 >= 128000) ? White : Black;
}
inline bool inspect(Source &s, Info &out) {
    out = Info{};
    if (s.size() == RawBytes) { out.raw = true; out.stride = Width / 4; return true; }
    uint8_t header[54];
    if (s.size() < sizeof(header) || !s.readAt(0, header, sizeof(header))) return false;
    if (header[0] != 'B' || header[1] != 'M') return false;
    const uint32_t dib = u32(header + 14);
    const int32_t width = int32_t(u32(header + 18)), height = int32_t(u32(header + 22));
    const uint16_t bits = u16(header + 28);
    if (dib < 40 || dib > 4096 || width != int32_t(Width) ||
        (height != int32_t(Height) && height != -int32_t(Height)) ||
        u16(header + 26) != 1 || u32(header + 30) != 0 ||
        (bits != 1 && bits != 8 && bits != 24)) return false;
    out.topDown = height < 0; out.bits = bits;
    out.offset = u32(header + 10);
    out.stride = ((Width * bits + 31) / 32) * 4;
    if (out.offset < 14 + dib || out.offset > s.size() ||
        size_t(out.stride) * Height > s.size() - out.offset) return false;
    if (bits <= 8) {
        const uint32_t used = u32(header + 46);
        const uint32_t count = used ? used : (1u << bits);
        if (count > (1u << bits) || 14 + dib + count * 4 > out.offset) return false;
        out.paletteCount = uint16_t(count);
        for (unsigned i = 0; i < count; ++i) {
            uint8_t entry[4];
            if (!s.readAt(14 + dib + i * 4, entry, 4)) return false;
            out.palette[i] = rgb(entry[2], entry[1], entry[0]);
        }
    }
    return true;
}
inline bool decodeRow(Source &s, const Info &info, unsigned y,
                      uint8_t black[PlaneRowBytes], uint8_t red[PlaneRowBytes]) {
    if (y >= Height) return false;
    uint8_t input[Width * 3];  // <=1200 bytes, used only after HTTPS has closed
    const unsigned row = info.raw || info.topDown ? y : Height - 1 - y;
    const size_t length = info.raw ? Width / 4 : info.stride;
    if (!s.readAt(info.offset + size_t(row) * length, input, length)) return false;
    memset(black, 0xff, PlaneRowBytes); memset(red, 0, PlaneRowBytes);
    for (unsigned x = 0; x < Width; ++x) {
        uint8_t color;
        if (info.raw) color = (input[x / 4] >> (6 - (x % 4) * 2)) & 3;
        else if (info.bits == 24) color = rgb(input[x * 3 + 2], input[x * 3 + 1], input[x * 3]);
        else {
            unsigned index = info.bits == 1 ? (input[x / 8] >> (7 - x % 8)) & 1 : input[x];
            if (index >= info.paletteCount) return false;
            color = info.palette[index];
        }
        if (color == Black) black[x / 8] &= ~(0x80u >> (x % 8));
        if (color == Red || color == Yellow) red[x / 8] |= 0x80u >> (x % 8);
    }
    return true;
}
} // namespace image
