// 8-bit RGB images. PNG, PPM and BMP with no external libraries.
#pragma once
#include "core.hpp"
#include <vector>

namespace mtb {
struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> px; // RGB, row by row
    Image() = default;
    Image(int w_, int h_) : w(w_), h(h_), px(size_t(w_) * h_ * 3) {}
    uint8_t* row(int y) { return px.data() + size_t(y) * w * 3; }
    const uint8_t* row(int y) const { return px.data() + size_t(y) * w * 3; }
};

Image loadImage(const std::string& path);
void saveImage(const std::string& path, const Image& im);

// Row-at-a-time PPM reader, so 32K inputs never have to fit in RAM.
struct PpmReader {
    File file;
    int w = 0, h = 0;
    explicit PpmReader(const std::string& path);
    void readRow(uint8_t* rgb) { file.read(rgb, size_t(w) * 3); }
};
} // namespace mtb
