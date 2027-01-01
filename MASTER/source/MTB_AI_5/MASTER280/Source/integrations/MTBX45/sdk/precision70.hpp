// © 2026 MTBSTUDIOX
#pragma once
#include "mtbx.hpp"
namespace mtbx::core::precise {
// Neumaier correction, in the caller's deterministic input order.
struct Sum {
  double hi{}, lo{};
  void add(double x) {
    const double y = hi + x;
    lo += std::abs(hi) >= std::abs(x) ? (hi - y) + x : (x - y) + hi;
    hi = y;
  }
  void product(double x, double y) {
    auto p = x * y;
    add(p);
    add(std::fma(x, y, -p));
  }
  double value() const { return hi + lo; }
};
inline double dot3(Vec u, Vec v) {
  Sum s;
  s.product(u.x, v.x);
  s.product(u.y, v.y);
  s.product(u.z, v.z);
  return s.value();
}
inline double det2(double a, double b, double c, double d) {
  double p = b * c;
  return std::fma(a, d, -p) + std::fma(-b, c, p);
}
inline Vec area(Vec p, Vec v) {
  return {det2(p.y, p.z, v.y, v.z), det2(p.z, p.x, v.z, v.x),
          det2(p.x, p.y, v.x, v.y)};
}
inline double sinc(double x) {
  if (std::abs(x) > 1e-3)
    return std::sin(x) / x;
  double t = x * x;
  return std::fma(t, std::fma(t, 1. / 120, -1. / 6), 1.);
}
} // namespace mtbx::core::precise
