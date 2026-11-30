#include "frame_store.h"

bool validateFrame(const char *path) {
    FileImage source(path);
    image::Info info;
    if (!image::inspect(source, info)) return false;
    uint8_t black[image::PlaneRowBytes], red[image::PlaneRowBytes];
    for (unsigned y = 0; y < image::Height; ++y) {
        if (!image::decodeRow(source, info, y, black, red)) return false;
        yield();
    }
    return true;
}

bool sameFrame(const char *left, const char *right) {
    File a = LittleFS.open(left, "r"), b = LittleFS.open(right, "r");
    if (!a || !b || a.size() != b.size()) return false;
    uint8_t ab[256], bb[256];
    while (a.available()) {
        int count = a.read(ab, sizeof(ab));
        if (count <= 0 || b.read(bb, count) != count || memcmp(ab, bb, count)) return false;
        yield();
    }
    return true;
}
