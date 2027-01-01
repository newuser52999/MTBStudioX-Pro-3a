// SPDX-License-Identifier: Apache-2.0
// MTBStudioX V10. Adapted review implementation from supplied module 19.
#pragma once
#include "mtb/core/scalar_traits.hpp"
#include "mtb/mod09_autodiff.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>
namespace mtb::math::mod19 {
using core::ScalarTraits;
using std::size_t;
template <class S> S log_det(S j) {
  if constexpr (mod09::is_dual_v<S>) {
    if (!(j.val > decltype(j.val)(0)))
      throw std::domain_error("det");
    return mod09::d_log(j);
  } else {
    if (!(j > S(0)))
      throw std::domain_error("det");
    return ScalarTraits<S>::log(j);
  }
}
template <class S>
S neo_hookean_2d_energy(const std::array<S, 4> &f, S mu, S l) {
  auto [a, b, c, d] = f;
  S j = log_det(a * d - b * c), h = mod09::make_scalar<S>(.5);
  return h * mu * (a * a + b * b + c * c + d * d - mod09::make_scalar<S>(2)) -
         mu * j + h * l * j * j;
}
template <class S>
std::array<S, 4> neo_hookean_2d_pk1(const std::array<S, 4> &f, S mu, S l) {
  auto [a, b, c, d] = f;
  S j = a * d - b * c, k = l * log_det(j) - mu, inv = S(1) / j;
  return {mu * a + k * (d * inv), mu * b - k * (c * inv),
          mu * c - k * (b * inv), mu * d + k * (a * inv)};
}
template <class S> auto strain(const std::array<S, 4> &f) {
  auto [a, b, c, d] = f;
  return std::array<S, 3>{S(.5) * (a * a + c * c - S(1)),
                          S(.5) * (a * b + c * d),
                          S(.5) * (b * b + d * d - S(1))};
}
template <class S> S stvk_2d_energy(const std::array<S, 4> &f, S m, S l) {
  auto [x, y, z] = strain(f);
  return m * (x * x + S(2) * y * y + z * z) + S(.5) * l * (x + z) * (x + z);
}
template <class S>
std::array<S, 4> stvk_2d_pk1(const std::array<S, 4> &f, S m, S l) {
  auto [x, y, z] = strain(f);
  S t = l * (x + z);
  x = S(2) * m * x + t;
  z = S(2) * m * z + t;
  y = S(2) * m * y;
  auto [a, b, c, d] = f;
  return {a * x + b * y, a * y + b * z, c * x + d * y, c * y + d * z};
}
struct XpbdParticle {
  std::array<double, 3> x{};
  double inv_mass = 1;
};
inline double xpbd_solve_distance(XpbdParticle &a, XpbdParticle &b, double L,
                                  double compliance, double dt,
                                  double &lambda) {
  if (!(dt > 0 && compliance >= 0 && a.inv_mass >= 0 && b.inv_mass >= 0 &&
        L >= 0))
    throw std::invalid_argument("XPBD");
  auto dist = [&] {
    const double dx=a.x[0]-b.x[0],dy=a.x[1]-b.x[1],dz=a.x[2]-b.x[2];
    if (dy==0. && dz==0.) return std::abs(dx);
    return std::hypot(dx,dy,dz);
  };
  double r = dist(), k = compliance / (dt * dt),
         den = a.inv_mass + b.inv_mass + k;
  if (r < 1e-15 || den == 0)
    return std::abs(r - L + k * lambda);
  double delta = -(r - L + k * lambda) / den;
  lambda += delta;
  // An axis-aligned constraint has an exact signed unit direction.
  if (a.x[1]==b.x[1] && a.x[2]==b.x[2] && std::isfinite(r) &&
      std::isfinite(delta*a.inv_mass) && std::isfinite(delta*b.inv_mass)) {
    const double u=std::copysign(1.,a.x[0]-b.x[0]);
    a.x[0]+=delta*a.inv_mass*u;
    b.x[0]-=delta*b.inv_mass*u;
    return std::abs(std::abs(a.x[0]-b.x[0])-L+k*lambda);
  }
  for (int i = 0; i < 3; i++) {
    double u = (a.x[i] - b.x[i]) / r;
    a.x[i] += delta * a.inv_mass * u;
    b.x[i] -= delta * b.inv_mass * u;
  }
  return std::abs(dist() - L + k * lambda);
}
template <class S> S sph_poly6_3d(S r, S h) {
  if (!(h > S(0)))
    throw std::invalid_argument("radius");
  if (r < S(0) || r > h)
    return S(0);
  S d = S(1) - (r / h) * (r / h);
  return S(315) * d * d * d / (S(64) * ScalarTraits<S>::pi() * h * h * h);
}
template <class S> S sph_spiky_3d(S r, S h) {
  if (!(h > S(0)))
    throw std::invalid_argument("radius");
  if (r < S(0) || r > h)
    return S(0);
  S d = S(1) - r / h;
  return S(15) * d * d * d / (ScalarTraits<S>::pi() * h * h * h);
}
template <class S> S taylor_green_kinetic_energy(S e, S v, S k, S t) {
  return e * ScalarTraits<S>::exp(S(-4) * v * k * k * t);
}
} // namespace mtb::math::mod19
