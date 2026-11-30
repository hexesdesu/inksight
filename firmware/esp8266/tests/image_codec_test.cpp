#include <algorithm>
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
#include "../src8266/image_codec.h"

struct MemorySource final : image::Source {
    std::vector<uint8_t> bytes;
    explicit MemorySource(size_t n = 0) : bytes(n) {}
    size_t size() override { return bytes.size(); }
    bool readAt(size_t offset, uint8_t *out, size_t n) override {
        if (offset > bytes.size() || n > bytes.size() - offset) return false;
        memcpy(out, bytes.data() + offset, n); return true;
    }
};
static void put16(std::vector<uint8_t> &v, unsigned offset, uint16_t x) {
    v[offset] = x & 255; v[offset + 1] = x >> 8;
}
static void put32(std::vector<uint8_t> &v, unsigned offset, uint32_t x) {
    for (unsigned i = 0; i < 4; ++i) v[offset + i] = (x >> (8 * i)) & 255;
}
static unsigned colorAt(unsigned x, unsigned y) { return (x / 8 + y) % 4; }
static void verifyRow(image::Source &source, const image::Info &info, unsigned y, bool mono = false) {
    uint8_t black[50], red[50];
    assert(image::decodeRow(source, info, y, black, red));
    for (unsigned x = 0; x < 400; ++x) {
        unsigned color = mono ? (x + y) % 2 : colorAt(x, y);
        assert(bool(black[x / 8] & (128 >> (x % 8))) == (color != image::Black));
        assert(bool(red[x / 8] & (128 >> (x % 8))) == (color == image::Red || color == image::Yellow));
    }
}
static MemorySource makeBmp(unsigned bits, bool topDown, bool reversePalette = false) {
    const unsigned count = bits == 1 ? 2 : bits == 8 ? 4 : 0;
    const unsigned offset = 54 + 4 * count, stride = ((400 * bits + 31) / 32) * 4;
    MemorySource result(offset + stride * 300);
    auto &v = result.bytes;
    v[0] = 'B'; v[1] = 'M'; put32(v, 2, v.size()); put32(v, 10, offset);
    put32(v, 14, 40); put32(v, 18, 400); put32(v, 22, topDown ? uint32_t(-300) : 300);
    put16(v, 26, 1); put16(v, 28, bits); put32(v, 46, count);
    const uint8_t rgb[4][3] = {{0,0,0},{255,255,255},{255,255,0},{255,0,0}};
    for (unsigned i = 0; i < count; ++i) {
        unsigned color = reversePalette && bits == 1 ? 1 - i : i;
        for (unsigned j = 0; j < 3; ++j) v[54 + i * 4 + j] = rgb[color][2 - j];
    }
    for (unsigned y = 0; y < 300; ++y) {
        size_t base = offset + (topDown ? y : 299 - y) * stride;
        for (unsigned x = 0; x < 400; ++x) {
            if (bits == 1) {
                unsigned index = (x + y) % 2;
                if (reversePalette) index = 1 - index;
                v[base + x / 8] |= index << (7 - x % 8);
            } else if (bits == 8) v[base + x] = colorAt(x, y);
            else for (unsigned j = 0; j < 3; ++j) v[base + x * 3 + j] = rgb[colorAt(x,y)][2-j];
        }
    }
    return result;
}
int main(int argc, char **argv) {
    if (argc == 2) {
        std::ifstream stream(argv[1], std::ios::binary);
        if (!stream) return 2;
        MemorySource file;
        file.bytes.assign(std::istreambuf_iterator<char>(stream), {});
        image::Info info;
        if (!image::inspect(file, info)) return 3;
        uint8_t black[50], red[50];
        for (unsigned y = 0; y < 300; ++y) if (!image::decodeRow(file, info, y, black, red)) return 4;
        std::puts("fixture accepted"); return 0;
    }
    MemorySource raw(image::RawBytes);
    for (unsigned y = 0; y < 300; ++y) for (unsigned x = 0; x < 400; ++x)
        raw.bytes[y * 100 + x / 4] |= colorAt(x,y) << (6 - x % 4 * 2);
    image::Info info;
    assert(image::inspect(raw, info) && info.raw);
    for (unsigned y = 0; y < 300; ++y) verifyRow(raw, info, y);
    // Valid raw data can begin with the ASCII characters BM.
    raw.bytes[0] = 'B'; raw.bytes[1] = 'M';
    assert(image::inspect(raw, info) && info.raw);
    for (unsigned bits : {1u, 8u, 24u}) for (bool topDown : {false, true}) {
        MemorySource bmp = makeBmp(bits, topDown);
        assert(image::inspect(bmp, info) && !info.raw);
        for (unsigned y = 0; y < 300; ++y) verifyRow(bmp, info, y, bits == 1);
    }
    MemorySource reverse = makeBmp(1, false, true);
    assert(image::inspect(reverse, info)); verifyRow(reverse, info, 0, true); verifyRow(reverse, info, 299, true);
    uint8_t black[50], red[50]; assert(!image::decodeRow(reverse, info, 300, black, red));
    for (unsigned kind = 0; kind < 7; ++kind) {
        MemorySource bad = makeBmp(8, false);
        switch (kind) {
        case 0: bad.bytes.pop_back(); break;
        case 1: put32(bad.bytes, 18, 401); break;
        case 2: put32(bad.bytes, 22, 301); break;
        case 3: put32(bad.bytes, 30, 1); break;
        case 4: put32(bad.bytes, 10, 0xfffffff0); break;
        case 5: put32(bad.bytes, 46, 257); break;
        case 6: put32(bad.bytes, 14, 0xffffffff); break;
        }
        assert(!image::inspect(bad, info));
    }
    MemorySource badIndex = makeBmp(8, true);
    assert(image::inspect(badIndex, info)); badIndex.bytes[info.offset] = 4;
    assert(!image::decodeRow(badIndex, info, 0, black, red));
    MemorySource html(100); html.bytes[0] = '<'; assert(!image::inspect(html, info));
    // Deterministic malformed-header corpus: rejection or a bounded row read.
    uint32_t seed = 17;
    for (unsigned i = 0; i < 2000; ++i) {
        MemorySource input(128);
        for (auto &value : input.bytes) { seed = seed * 1664525 + 1013904223; value = seed >> 24; }
        if (image::inspect(input, info)) image::decodeRow(input, info, 0, black, red);
    }
    std::puts("PASS: raw palette, raw BM-prefix, 1/8/24-bit BMP both orientations, reversed palette, malformed/truncated images, row bounds, 2000 malformed headers");
}
