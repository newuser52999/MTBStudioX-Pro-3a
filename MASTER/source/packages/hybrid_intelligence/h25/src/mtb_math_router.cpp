#include "mtbx/hi/mtb_math_router.hpp"
#include "mtbx/hi/precise_math_c.h"
#include <cmath>
namespace mtbx::h25 {
namespace detail {Result guarded(const Request&,double) noexcept;}
namespace {
Result failure(Tier tier,Status s) noexcept {Result o{};o.used=tier;o.status=s;return o;}
Result reference(const Request& r) noexcept {
    Result out{};out.used=Tier::ExactDD;
    if(!valid_shape(r))return out;
    if(r.count>max_offline_values){out.status=Status::TooLarge;return out;}
    for(std::size_t i=0;i<r.count;++i) {
        if(!std::isfinite(r.a[i]) || (uses_b(r.operation)&&!std::isfinite(r.b[i]))) {
            out.status=Status::NonFinite;return out;
        }
    }
    mtb_dd v{};
    switch(r.operation) {
        case Operation::Sum:v=mtb_dd_sum(r.a,r.count);break;
        case Operation::Dot:v=mtb_dd_dot(r.a,r.b,r.count);break;
        case Operation::Norm2:v=mtb_dd_norm2(r.a,r.count);break;
        case Operation::Expm1:v=mtb_dd_expm1({r.a[0],0});break;
        case Operation::Log1p:if(r.a[0]<=-1)return out;v=mtb_dd_log1p({r.a[0],0});break;
        case Operation::Hypot:v=mtb_dd_hypot({r.a[0],0},{r.b[0],0});break;
        case Operation::Multiply:v=mtb_dd_mul({r.a[0],0},{r.b[0],0});break;
    }
    out.value={v.hi,v.lo};
    out.status=std::isfinite(v.hi)&&std::isfinite(v.lo)?Status::ExactReference:Status::RangeError;
    return out;
}
}
Result route(const Request& r,const Policy& p) noexcept {
    if(!std::isfinite(p.relative_tolerance)||p.relative_tolerance<=0)
        return failure(p.requested,Status::InvalidInput);
    if(p.realtime&&p.requested!=Tier::FastRT)return failure(p.requested,Status::TierForbidden);
    switch(p.requested){
        case Tier::FastRT:return fast_rt(r);
        case Tier::ExactDD:
            if(!p.allow_offline_exact)return failure(p.requested,Status::TierForbidden);
            return reference(r);
        case Tier::Guarded:
            {
                // Below the guarded estimator floor a preliminary pass
                // cannot succeed. Use the existing offline accumulator once.
                if(p.allow_offline_exact && p.relative_tolerance<8*std::numeric_limits<double>::epsilon()
                   && (r.operation==Operation::Sum||r.operation==Operation::Dot)
                   && valid_shape(r) && r.count<=max_offline_values){
                    auto e=reference(r);
                    if(e.status==Status::NonFinite)return failure(Tier::Guarded,e.status);
                    e.escalated=true;return e;
                }
                auto o=detail::guarded(r,p.relative_tolerance);
                if((o.status==Status::NeedsOffline||o.status==Status::TooLarge)&&p.allow_offline_exact){
                    auto e=reference(r);e.escalated=true;return e;
                }
                return o;
            }
    }
    return failure(p.requested,Status::InvalidInput);
}
}
