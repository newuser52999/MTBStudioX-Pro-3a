#pragma once
#include <cstdint>
#include <optional>
#include <cmath>
#include <algorithm>
namespace mtbx::character::game_ai {
// World XZ. Each local offset belongs to [0,1024). The caller owns cell migration.
struct Axis { std::int64_t cell{}; double offset{}; };
struct Point { Axis x,z; };
struct Facing { double x{},z{1}; };
struct Waypoint { Point position; Facing forward; };

inline std::optional<double> delta(Axis target, Axis origin) noexcept {
    if (!(target.offset>=0 && target.offset<1024 && origin.offset>=0 && origin.offset<1024))
        return {};
    // Order first. Unsigned subtraction handles the full signed cell range.
    const bool neg=target.cell<origin.cell;
    const auto a=static_cast<std::uint64_t>(target.cell);
    const auto b=static_cast<std::uint64_t>(origin.cell);
    const auto gap=neg ? b-a : a-b;
    if (gap>4) return {};
    if (!gap) return target.offset-origin.offset;
    const double destination_offset=neg ? origin.offset : target.offset;
    const double start_offset=neg ? target.offset : origin.offset;
    const double distance=(1024.0-start_offset)+destination_offset+1024.0*static_cast<double>(gap-1);
    return neg ? -distance : distance;
}
inline bool unit(Facing& f) noexcept {
    if (!std::isfinite(f.x) || !std::isfinite(f.z)) return false;
    const double m=std::max(std::abs(f.x),std::abs(f.z));
    if (!(m>0)) return false;
    f.x/=m; f.z/=m;
    const double length=std::sqrt(f.x*f.x+f.z*f.z);
    f.x/=length; f.z/=length;
    return true;
}
}
