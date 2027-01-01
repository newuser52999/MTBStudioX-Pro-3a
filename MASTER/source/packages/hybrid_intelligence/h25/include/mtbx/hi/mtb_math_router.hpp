#pragma once
#include "fast_math.hpp"
namespace mtbx::h25 {
struct Policy {
    Tier requested=Tier::Guarded;
    bool realtime=false;
    bool allow_offline_exact=false;
    double relative_tolerance=1e-13;
};
// FastRT is explicitly approximate. Real-time calls refuse the other tiers;
// no hidden fallback can execute an exact reduction inside a real-time call.
// Guarded escalation occurs only with explicit offline permission.
[[nodiscard]] Result route(const Request&,const Policy&) noexcept;
}
