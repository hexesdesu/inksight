#pragma once
#include <LittleFS.h>
#include "image_codec.h"

class FileImage final : public image::Source {
    File file;
public:
    explicit FileImage(const char *path) : file(LittleFS.open(path, "r")) {}
    size_t size() override { return file ? file.size() : 0; }
    bool readAt(size_t offset, uint8_t *out, size_t length) override {
        return file && offset <= file.size() && length <= file.size() - offset &&
               file.seek(offset, SeekSet) && file.read(out, length) == int(length);
    }
};
bool validateFrame(const char *path);
bool sameFrame(const char *left, const char *right);
