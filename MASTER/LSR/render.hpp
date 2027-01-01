// CPU ray tracer and path tracer with BVH, GGX metal, glass, and an edge-aware denoiser.
#pragma once
#include "image.hpp"
#include "mesh.hpp"

namespace mtb {
// Positions are absolute doubles. Mesh data is in unscaled anchor-local units.
struct WorldView {
    world::FloatingOrigin frame;
    WorldPoint anchor, target;
};
struct RenderOptions {
    int width = 960, height = 540, spp = 32, bounces = 6;
    bool path = true;     // false = Whitted ray tracing
    bool denoise = true;  // path tracing only
    uint32_t seed = 1;
    const WorldView* view = nullptr; // immutable for the synchronous render call
};
// obj may be null: a built-in scene is rendered.
Image render(const Mesh* obj, const RenderOptions& opt);
} // namespace mtb
