#pragma once
#include "mtbx/hi/mtb_math_router.hpp"
#include <cmath>
#include <limits>
namespace mtb::hm25 {
using namespace mtbx::h25;
// The application selects latency constraints, never an algorithm tier.
// Retain the low limb when scene spacing can exceed a micrometre.
// Inputs are in world units. No new persistent coordinates are needed.
inline double steering_delta(double delta,double residual,double position) noexcept {
    return std::abs(position)>=0x1p33 ? delta-residual : delta;
}
inline double planar_norm(double x,double y) noexcept {
    if(y==0)return std::abs(x);
    if(x==0)return std::abs(y);
    return std::hypot(x,y);
}
inline Result checked(Request r,Policy policy) noexcept {
    const auto tolerance=policy.relative_tolerance;
    if(policy.requested==Tier::FastRT && (r.operation==Operation::Multiply || r.operation==Operation::Dot)
       && std::isfinite(tolerance) && tolerance>0) return fast_rt_checked(r);
    auto answer=route(r,policy);
    if(!answer.usable()) return answer;
    // A finite DD pair cannot represent arbitrary exponents. Decline a rounded
    // zero product or a dot containing potential underflow, even if cancellation
    // could explain a zero. Re-evaluate original decimal text off the hot path.
    // guarded_math.cpp already rejected tiny products before EstimateAccepted.
    // FastRT uses its one-pass checked variant. Only DD escalation needs a scan.
    if(answer.used==Tier::ExactDD &&
       (r.operation==Operation::Multiply || r.operation==Operation::Dot)) {
        for(std::size_t i=0;i<r.count;++i)
            if(r.a[i]!=0 && r.b[i]!=0 &&
               std::fabs(r.a[i]*r.b[i])<std::numeric_limits<double>::min()) {
                answer.status=Status::RangeError;
                break;
            }
    }
    return answer;
}
inline Result evaluate(Request r,bool realtime=false,double tolerance=1e-13) noexcept {
    return checked(r,{realtime?Tier::FastRT:Tier::Guarded,realtime,!realtime,tolerance});
}
}
