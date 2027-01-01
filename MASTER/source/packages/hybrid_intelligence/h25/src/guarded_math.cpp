// C++20 boundary; reuse H2.4 compensated sum.
#include "mtbx/hi/mtb_math_types.hpp"
#include "mtbx/hi/precise_math.hpp"
#include <array>
#include <cmath>
#include <limits>
#include <span>
namespace mtbx::h25::detail {
Result guarded(const Request& r,double tolerance) noexcept {
    Result out{};out.used=Tier::Guarded;
    if(r.count>max_guarded_values){out.status=Status::TooLarge;return out;}
    if(!valid_shape(r))return out;
    double abs_total=0, value=0;
    if(r.operation!=Operation::Dot && r.operation!=Operation::Sum) for(std::size_t i=0;i<r.count;++i) {
        if(!std::isfinite(r.a[i]) || (uses_b(r.operation)&&!std::isfinite(r.b[i]))) {
            out.status=Status::NonFinite;return out;
        }
    }
    // Guarded path is off the real-time thread. H2.4 is the only implementation
    // of its compensated reduction; product rounding is condition-gated.
    namespace p=mtbx::hi::precise;
    if(r.operation==Operation::Sum || r.operation==Operation::Dot) {
        // Restrict the working set to the accumulator. No product array.
        p::NeumaierAccumulator acc;
        const bool dot=r.operation==Operation::Dot;
        for(std::size_t i=0;i<r.count;++i) {
            const double x=r.a[i], y=dot?r.b[i]:1.;
            const double m=x*y;
            if(!std::isfinite(m) || (dot && std::fabs(m)<std::numeric_limits<double>::min() && x!=0 && y!=0)){
                for(std::size_t j=i;j<r.count;++j)
                    if(!std::isfinite(r.a[j])||(dot&&!std::isfinite(r.b[j]))){out.status=Status::NonFinite;return out;}
                out.status=Status::NeedsOffline;return out;
            }
            acc.add(m);
            abs_total+=std::fabs(m);
        }
        value=acc.value();
    } else {
        // All these use library binary64 operations, not a second DD algorithm.
        switch(r.operation) {
            case Operation::Norm2:
                // HM2.0: repeated hypot rounds at every step, catastrophically
                // for subnormal inputs. Reuse the compensated sum for long vectors.
                if(r.count<=8){
                    for(std::size_t i=0;i<r.count;++i)value=std::hypot(value,r.a[i]);
                }else{
                    double peak=0;
                    for(std::size_t i=0;i<r.count;++i)peak=std::fmax(peak,std::fabs(r.a[i]));
                    if(peak>0){
                        p::NeumaierAccumulator squares;
                        for(std::size_t i=0;i<r.count;++i){
                            const double x=r.a[i]/peak;
                            squares.add(x*x);
                        }
                        value=peak*std::sqrt(squares.value());
                    }
                }
                if(value>0 && value<std::numeric_limits<double>::min()){
                    out.status=Status::NeedsOffline;return out;
                }
                break;
            case Operation::Expm1:value=std::expm1(r.a[0]);break;
            case Operation::Log1p:if(r.a[0]<=-1)return out;value=std::log1p(r.a[0]);break;
            case Operation::Hypot:value=std::hypot(r.a[0],r.b[0]);break;
            case Operation::Multiply:
                value=r.a[0]*r.b[0];
                if(r.a[0]!=0&&r.b[0]!=0&&std::fabs(value)<std::numeric_limits<double>::min()){
                    out.status=Status::NeedsOffline;return out;
                }
                break;
            default:return out;
        }
        abs_total=std::fabs(value);
    }
    out.value.hi=value;
    if(!std::isfinite(value)||!std::isfinite(abs_total)){
        out.status=Status::NeedsOffline;return out;
    }
    // Conservative heuristic: do not claim an error certificate. A severe
    // cancellation or tighter-than-binary64 request requires reference work.
    constexpr double eps=std::numeric_limits<double>::epsilon();
    const double len=static_cast<double>(r.count+1U);
    const double f=8.0*eps*(r.operation==Operation::Norm2&&r.count<=8?len:1.0+2.0*len*eps);
    const double ratio=value==0?(abs_total==0?1.0:std::numeric_limits<double>::infinity()):abs_total/std::fabs(value);
    out.relative_estimate=f*ratio;
    if(!std::isfinite(out.relative_estimate)||out.relative_estimate>tolerance){
        out.status=Status::NeedsOffline;return out;
    }
    out.status=Status::EstimateAccepted;return out;
}
}
