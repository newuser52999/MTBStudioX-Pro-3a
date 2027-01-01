#pragma once
#include "image.hpp"
#include <array>
#include <cmath>
#include <span>

namespace mtb::inference {
// Packed RGB8 to packed RGB FP32. The caller supplies the model's channel
// order separately if it requires BGR, planar input or a different color space.
struct RGBContract {
    float scale;
    std::array<float,3> mean, deviation;
};
inline constexpr RGBContract unitRGB{1.f/255.f, {}, {1,1,1}};
inline constexpr RGBContract signedRGB{1.f/255.f, {.5f,.5f,.5f}, {.5f,.5f,.5f}};
inline void prepareRGB(const Image& image, std::span<float> output, RGBContract c) {
    if (image.w<=0 || image.h<=0 || output.size()!=image.px.size() ||
        uint64_t(image.w)*uint64_t(image.h)*3!=output.size()) fail("bad RGB shape");
    if (!std::isfinite(c.scale) || c.scale<=0) fail("bad RGB scale");
    for (int k=0;k<3;++k) {
        if (!std::isfinite(c.mean[k]) || !std::isfinite(c.deviation[k]) || c.deviation[k]<=0 ||
            !std::isfinite((255.f*c.scale-c.mean[k])/c.deviation[k]) ||
            !std::isfinite(-c.mean[k]/c.deviation[k])) fail("bad RGB statistics");
    }
    for (size_t i=0;i<output.size();i+=3)
        for (int k=0;k<3;++k)
            output[i+k]=(image.px[i+k]*c.scale-c.mean[k])/c.deviation[k];
}
} // namespace mtb::inference
