// © 2026 MTBSTUDIOX
#pragma once
#include "geometry.hpp"
namespace mtb::physics45::advanced::rigid {
struct Mass {
  double kg{};
  V centre{};
  sdkcore::InverseTensor inverse{};
};
Mass properties(const Collider &, double radius, double density);
void assign(Body &, Collider &, double density);
void validateRig(const State &, const Scene &);
void applyFields(State &, Scene &, const Config &, double);
void drift(Body &, double, bool);
void solve(State &, Scene &, const Config &, double);
inline bool broken(const State &s, unsigned row) {
  auto i = s.damage.find(row);
  return i != s.damage.end() && i->second >= 1;
}
inline bool tune(Runtime &r, unsigned lo, unsigned hi) {
  return r.tune_iterations(
      lo, hi, [=](Mode, Stats, Diagnostics d) -> std::optional<unsigned> {
        if (!d.rigidRows)
          return {};
        return std::clamp(d.rigidSweeps + 2u, lo, hi);
      });
}
} // namespace mtb::physics45::advanced::rigid
