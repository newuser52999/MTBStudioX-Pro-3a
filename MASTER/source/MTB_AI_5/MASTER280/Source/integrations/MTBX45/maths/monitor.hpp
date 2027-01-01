// © 2026 MTBSTUDIOX
#pragma once
#include "network.hpp"
namespace mtb::physics45::advanced {
struct Invariants {
  double mass{}, kinetic{};
  V momentum{}, angular{};
};
// Diagnostic in world coordinates. Omit static bodies and locked rotation.
inline Invariants measure(const Scene &scene, Mode mode,
                          const Setup &opts = {}) {
  using namespace sdkcore::precise;
  Sum m, e, p[3], l[3];
  auto add = [](Sum *sums, V v) {
    sums[0].add(v.x);
    sums[1].add(v.y);
    sums[2].add(v.z);
  };
  auto read = [](Sum *sums) {
    return V{sums[0].value(), sums[1].value(), sums[2].value()};
  };
  for (auto &b : scene) {
    auto &a = b.sphere.body;
    if (a.inverseMass == 0)
      continue;
    if (!(a.inverseMass > 0 && std::isfinite(a.inverseMass)) ||
        !finite(a.position) || !finite(a.velocity))
      throw std::invalid_argument("dynamic state");
    double w = 1 / a.inverseMass;
    m.add(w);
    auto momentum = a.velocity * w;
    add(p, momentum);
    e.add(.5 * dot3(a.velocity, momentum));
    add(l, area(a.position, momentum));
    auto it = opts.shapes.find(b.sphere.id);
    if (mode == Mode::V1 ||
        (it != opts.shapes.end() && it->second.shape == Shape::Box))
      continue;
    auto omega = b.angular.velocity;
    auto spin = rotate(
        b, sdkcore::InertiaFactor(b.inertia).solve(rotate(b, omega, true)));
    add(l, spin);
    e.add(.5 * dot3(omega, spin));
  }
  Invariants i{m.value(), e.value(), read(p), read(l)};
  if (!(i.kinetic >= 0 && std::isfinite(i.kinetic) && std::isfinite(i.mass) &&
        finite(i.momentum) && finite(i.angular)))
    throw std::overflow_error("invariants");
  return i;
}
// Optional bounded policy for the existing explicitly invoked advisor.
// Remain deterministic and freeze the resulting budget in the V9 checkpoint.
inline bool tune_network(Runtime &r, unsigned low, unsigned high) {
  auto current = r.config().solver.iterations;
  return r.tune_iterations(
      low, high, [=](Mode, Stats, Diagnostics d) -> std::optional<unsigned> {
        if (!d.networkSteps && !d.networkFallbacks)
          return {};
        auto budget = d.networkFallbacks
                          ? current * 2
                          : std::max(1u, (d.networkSteps + 1) / 2 + 1);
        return std::clamp(budget, low, high);
      });
}
} // namespace mtb::physics45::advanced
