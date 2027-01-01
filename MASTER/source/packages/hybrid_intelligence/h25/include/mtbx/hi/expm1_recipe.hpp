#pragma once
#include <array>
#include <cmath>
namespace mtbx::h25::recipe {
// H2.5 illustrative FastRT approximation: expm1(x)/x, |x|<=1/8.
// H2.4 C ABI oracle samples at 32 Chebyshev nodes, degree 10, offline DCT.
// Independent validation on sampled points; NOT a proof over the continuum.
// No exact DD calls or data load on runtime path. 88 bytes of coefficients.
// No extrapolation; caller uses existing native or H2.4 route outside domain.
inline constexpr std::array<double,11> expm1_coeff{{
0x1.00556223263f0p+0,
0x1.0040071ce392cp-4,
0x1.55999fb24c0b1p-10,
0x1.558e3d280301fp-16,
0x1.1138160896037p-22,
0x1.6c4446dcf5722p-29,
0x1.a0483fc2452f9p-36,
0x1.a043ccbc17380p-43,
0x1.72014df984e7dp-50,
0x1.2e2191cb2e88ep-57,
0x1.228239240ec73p-64,
 }};
[[nodiscard]] inline bool expm1_small(double x,double& out) noexcept {
    if(!std::isfinite(x)||std::fabs(x)>0.125)return false;
    const double t=8.0*x;double b1=0,b2=0;
    for(std::size_t j=expm1_coeff.size();j-- > 1;){
        const double b=2.0*t*b1-b2+expm1_coeff[j];b2=b1;b1=b;
    }
    out=x*(t*b1-b2+expm1_coeff[0]);return true;
}
}
