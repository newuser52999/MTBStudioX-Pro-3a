#pragma once
#include "mtbx/character/locomotion_motion.hpp"
#include <algorithm>
#include <cmath>
#include <optional>

#include "game_space.hpp"
namespace mtbx::character::game_ai {
// Samples at 1/3, 2/3 and 1 second. Local +Z forward, +X right.
inline std::optional<MotionFeatures> query(MotionFeatures pose, Point root, Facing forward,
                                          const std::array<Waypoint,3>& path) noexcept {
    if (!unit(forward)) return {};
    for (std::size_t i=12;i<pose.size();++i) if (!std::isfinite(pose[i])) return {};
    for (std::size_t i=0;i<path.size();++i) {
        auto x=delta(path[i].position.x,root.x), z=delta(path[i].position.z,root.z);
        auto f=path[i].forward;
        if (!x || !z || !unit(f)) return {};
        pose[2*i]=static_cast<float>(*x*forward.z-*z*forward.x);
        pose[2*i+1]=static_cast<float>(*x*forward.x+*z*forward.z);
        pose[6+2*i]=static_cast<float>(f.x*forward.z-f.z*forward.x);
        pose[7+2*i]=static_cast<float>(f.x*forward.x+f.z*forward.z);
    }
    return pose;
}
// Offline comparison of discrete policy logits. First index wins ties.
// Use the FP32 policy when a candidate fails or its reference is ambiguous.
inline bool agrees(std::span<const float> reference, std::span<const float> trial,
                   float tolerance) noexcept {
    if (reference.empty() || trial.size()!=reference.size() ||
        !std::isfinite(tolerance) || tolerance<0) return false;
    std::size_t a=0,b=0;
    for (std::size_t i=0;i<reference.size();++i) {
        if (!std::isfinite(reference[i]) || !std::isfinite(trial[i]) ||
            std::abs(double(reference[i])-trial[i])>tolerance) return false;
        if (reference[i]>reference[a]) a=i;
        if (trial[i]>trial[b]) b=i;
    }
    if (a!=b) return false;
    for (std::size_t i=0;i<reference.size();++i)
        if (i!=a && double(reference[a])-reference[i]<=2.0*tolerance) return false;
    return true;
}
}
