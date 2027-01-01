#include "mtbx/hi/fast_math.hpp"
#include <cmath>
namespace mtbx::h25 {
template<bool checked> static Result fast_kernel(const Request& r) noexcept {
    Result out{};
    if(!valid_shape(r)) return out;
    if(r.count>max_rt_values) {out.status=Status::TooLarge;return out;}
    double value=0;
    if(r.operation!=Operation::Sum && r.operation!=Operation::Dot)
    for(std::size_t i=0;i<r.count;++i) {
        if(!std::isfinite(r.a[i]) || (uses_b(r.operation)&&!std::isfinite(r.b[i]))) {
            out.status=Status::NonFinite;return out;
        }
    }
    switch(r.operation) {
        case Operation::Sum:
        case Operation::Dot: {
            // One pass on ordinary data. Revisit only poorly conditioned sums.
            const bool dot=r.operation==Operation::Dot;
            double residual=0, magnitude=0;
            auto add=[](double& total,double x) noexcept {
                const double next=total+x;
                const double lost=std::fabs(total)>=std::fabs(x)
                    ? (total-next)+x : (x-next)+total;
                total=next;
                return lost;
            };
            for(std::size_t i=0;i<r.count;++i){
                const double left=r.a[i],right=dot?r.b[i]:1.;
                if(!std::isfinite(left)||!std::isfinite(right)){
                    out.status=Status::NonFinite;return out;
                }
                const double term=left*right;
                if constexpr(checked){
                    if(dot && std::fabs(term)<std::numeric_limits<double>::min() && left!=0 && right!=0){
                        out.status=Status::RangeError;return out;
                    }
                }
                magnitude+=std::fabs(term);
                residual+=add(value,term);
            }
            value+=residual;
            // The 1/128 trigger is a heuristic, not an accuracy certificate.
            // Two extra residual levels cover cancellation even after a large
            // intermediate. One bounded retry, no allocations or offline calls.
            if(magnitude>0 && std::fabs(value)<=magnitude*0x1p-7){
                double hi=0,lo=0,tail=0;
                auto accumulate=[&](double x){tail+=add(lo,add(hi,x));};
                for(std::size_t i=0;i<r.count;++i){
                    const double x=r.a[i];
                    if(dot){
                        const double y=r.b[i],term=x*y;
                        accumulate(term);
                        accumulate(std::fma(x,y,-term));
                    }else accumulate(x);
                }
                tail+=add(hi,lo);
                value=hi+tail;
            }
            break;
        }
        case Operation::Norm2: {
            // HM2.0: keep the ordinary short-vector loop. Rescale extremes
            // before squaring and compensate long reductions without allocation.
            double peak=0;
            for(std::size_t i=0;i<r.count;++i)peak=std::fmax(peak,std::fabs(r.a[i]));
            if(peak==0)break;
            if(peak>=0x1p-450 && peak<=0x1p450 && r.count<=32){
                for(std::size_t i=0;i<r.count;++i)value+=r.a[i]*r.a[i];
                value=std::sqrt(value);
            }else{
                double correction=0;
                for(std::size_t i=0;i<r.count;++i){
                    const double x=r.a[i]/peak;
                    const double term=x*x-correction;
                    const double next=value+term;
                    correction=(next-value)-term;
                    value=next;
                }
                value=peak*std::sqrt(value);
            }
            break;
        }
        case Operation::Expm1: value=std::expm1(r.a[0]);break;
        case Operation::Log1p: if(r.a[0]<=-1)return out;value=std::log1p(r.a[0]);break;
        case Operation::Hypot: value=std::hypot(r.a[0],r.b[0]);break;
        case Operation::Multiply:
            value=r.a[0]*r.b[0];
            if constexpr(checked){
                if(std::fabs(value)<std::numeric_limits<double>::min() && r.a[0]!=0 && r.b[0]!=0){
                    out.status=Status::RangeError;return out;
                }
            }
            break;
    }
    out.value.hi=value;
    if(!std::isfinite(value)){out.status=Status::RangeError;return out;}
    out.status=Status::Approximate;return out;
}
Result fast_rt(const Request& r) noexcept {return fast_kernel<false>(r);}
Result fast_rt_checked(const Request& r) noexcept {return fast_kernel<true>(r);}
}
