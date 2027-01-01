#pragma once
#ifdef MTB_HM_AML_V10
#include "shared/hm25.hpp"
#endif
#include "expanded_scene.hpp"
#include "solver.hpp"
namespace mtb::physics45::advanced {
inline V operator+(V a, V b) { return sdkcore::plus(a, b); }
inline V operator-(V a, V b) { return sdkcore::ex_add(a, b, -1); }
inline V operator-(V a) { return {-a.x, -a.y, -a.z}; }
inline V operator*(V a, double k) { return sdkcore::mul(a, k); }
inline double norm(V a) {
#ifdef MTB_HM_AML_V10
  const double peak=std::max({std::abs(a.x),std::abs(a.y),std::abs(a.z)});
  if(peak>0 && (peak<0x1p-450 || peak>0x1p450)){
    const double v[]={a.x,a.y,a.z};
    const auto r=mtb::hm25::evaluate({mtb::hm25::Operation::Norm2,v,nullptr,3},true);
    if(r.usable())return r.value.hi+r.value.lo;
  }
#endif
  return std::hypot(a.x,a.y,a.z);
}
inline V unit(V a) {
  auto n = norm(a);
  if (!(n > 0 && std::isfinite(n)))
    throw std::invalid_argument("direction");
  return {a.x / n, a.y / n, a.z / n};
}
inline V cross(V a, V b) { return sdkcore::tensor_cross(a, b); }
inline V pos(const Body &b) { return b.sphere.body.position; }
inline V rotate(const Body &b, V v, bool inverse = false) {
  auto q = sdkcore::normalized_rotation(b.angular.orientation);
  if (inverse)
    q = {q.w, -q.x, -q.y, -q.z};
  return sdkcore::tensor_rotate(q, v);
}
V support(const Body &, const Collider &, V);
sdkcore::ExpandedBounds bounds(const Body &, const Collider &);
} // namespace mtb::physics45::advanced
