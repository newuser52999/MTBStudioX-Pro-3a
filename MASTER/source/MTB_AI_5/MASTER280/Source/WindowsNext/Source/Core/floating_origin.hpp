#pragma once
#include <cmath>
#include <limits>
#include <stdexcept>

namespace mtb::world {
struct Point { double x=0, y=0, z=0; };
inline bool finite(Point p) noexcept {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
inline double relative(double value, double origin) noexcept { return value-origin; }
inline float narrow(double value) {
    if (!std::isfinite(value) || std::abs(value)>(std::numeric_limits<float>::max)())
        throw std::range_error("position outside local FP32 range");
    return static_cast<float>(value);
}
inline Point offset(Point p, Point o) noexcept {
    return {relative(p.x,o.x),relative(p.y,o.y),relative(p.z,o.z)};
}
// One per view. Advance once after simulation, before dispatching frame jobs.
// Copy a snapshot into asynchronous work. No history is shared between views.
class FloatingOrigin {
    Point now_{}, previous_{};
    bool started_=false;
public:
    bool advance(Point camera, bool cut=false) noexcept {
        if (!finite(camera)) return false;
        previous_=started_ && !cut ? now_ : camera;
        now_=camera;
        started_=true;
        return true;
    }
    Point current() const noexcept { return now_; }
    Point previous() const noexcept { return previous_; }
    Point local(Point absolute) const noexcept { return offset(absolute,now_); }
    Point previous_local(Point last_absolute) const noexcept { return offset(last_absolute,previous_); }
    // Transform the old world position into today's frame for motion/physics.
    Point motion(Point current_world,Point previous_world) const noexcept {
        return offset(current_world,previous_world);
    }
};
} // namespace mtb::world
