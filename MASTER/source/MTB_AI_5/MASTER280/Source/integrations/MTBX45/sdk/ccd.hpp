#pragma once
#include "precision70.hpp"
#include <optional>
namespace mtbx::core {
// Linear swept spheres; returns first contact time in [0, dt].
inline std::optional<double> sphere_toi(Vec a, Vec va, double ra, Vec b, Vec vb,
                                        double rb, double dt) {
  if (!finite(a) || !finite(b) || !finite(va) || !finite(vb) ||
      !std::isfinite(ra) || !std::isfinite(rb) || ra <= 0 || rb <= 0 ||
      !std::isfinite(dt) || dt < 0)
    throw std::invalid_argument("invalid sweep");
  Vec p{a.x - b.x, a.y - b.y, a.z - b.z},
      v{va.x - vb.x, va.y - vb.y, va.z - vb.z};
  double r = ra + rb;
  if (!finite(p) || !finite(v) || !std::isfinite(r))
    throw std::overflow_error("sweep differences");
  // Independent power-of-two units avoid squaring extreme scene scales.
  int pe =
      std::ilogb(std::max({std::abs(p.x), std::abs(p.y), std::abs(p.z), r}));
  auto scale = [](Vec x, int e) {
    return Vec{std::scalbn(x.x, -e), std::scalbn(x.y, -e),
               std::scalbn(x.z, -e)};
  };
  p = scale(p, pe);
  r = std::scalbn(r, -pe);
  precise::Sum gap;
  gap.product(p.x, p.x);
  gap.product(p.y, p.y);
  gap.product(p.z, p.z);
  gap.product(-r, r);
  double c = gap.value();
  if (c <= 0)
    return 0.;
  double speed = std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)});
  if (speed == 0 || dt == 0)
    return std::nullopt;
  int ve = std::ilogb(speed);
  v = scale(v, ve);
  double h = precise::dot3(p, v);
  if (h >= 0)
    return std::nullopt;
  // |v|² r² - |p x v|² avoids subtracting two large axial terms.
  Vec areaVec = precise::area(p, v);
  double m = std::max({r, std::abs(areaVec.x), std::abs(areaVec.y), std::abs(areaVec.z)});
  if (m == 0)
    throw std::overflow_error("sweep aspect ratio");
  int e = std::ilogb(m);
  areaVec = scale(areaVec, e);
  double radius = std::scalbn(r, -e);
  precise::Sum disc;
  for (double u : {v.x, v.y, v.z}) {
    double z = radius * u;
    disc.product(z, z);
    disc.add(2 * z * std::fma(radius, u, -z));
  }
  disc.product(-areaVec.x, areaVec.x);
  disc.product(-areaVec.y, areaVec.y);
  disc.product(-areaVec.z, areaVec.z);
  if (disc.value() < 0)
    return std::nullopt;
  double root = std::scalbn(std::sqrt(disc.value()), e);
  double t = std::scalbn(c / (-h + root), pe - ve);
  if (t > dt)
    return std::nullopt;
  return t;
}
} // namespace mtbx::core
