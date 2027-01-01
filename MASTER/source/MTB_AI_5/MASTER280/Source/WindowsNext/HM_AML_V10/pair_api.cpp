#include "mtb/mod12_optimal_transport.hpp"
#include "mtb/mod14_tensor_decomposition.hpp"
// Link the same implementation from Rust. Reject nonfinite matrix inputs.
extern "C" double mtb_aml_log_pair(double x,double y) noexcept {
    return mtb::math::mod12::log_pair(x,y);
}
extern "C" int mtb_aml_singular_pair(double a,double b,double c,double d,double* out) noexcept {
    if(!out||!std::isfinite(a)||!std::isfinite(b)||!std::isfinite(c)||!std::isfinite(d))return 0;
    const auto s=mtb::math::mod14::singular_pair(a,b,c,d);
    if(!std::isfinite(s[0]))return 0;
    out[0]=s[0];out[1]=s[1];return 1;
}
