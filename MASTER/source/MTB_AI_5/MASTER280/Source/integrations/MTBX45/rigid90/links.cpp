// © 2026 MTBSTUDIOX
#include "contact.hpp"
#include "rigid.hpp"
#include <numbers>
namespace mtb::physics45::advanced::rigid {
using contact::check;
using Q = sdkcore::Quaternion;
using K = Mechanism;
namespace {
constexpr double pi = std::numbers::pi;
constexpr double inf = std::numeric_limits<double>::infinity();
size_t lookupId(const Scene &v, Id id) {
  auto p = std::lower_bound(v.begin(), v.end(), id,
                            [](auto &b, Id k) { return b.sphere.id < k; });
  check(p != v.end() && p->sphere.id == id);
  return size_t(p - v.begin());
}
Q mulQ(Q a, Q b) {
  V u{a.x, a.y, a.z}, v{b.x, b.y, b.z};
  auto x = v * a.w + u * b.w + cross(u, v);
  return {a.w * b.w - dot(u, v), x.x, x.y, x.z};
}
Q conj(Q q) { return {q.w, -q.x, -q.y, -q.z}; }
V logQ(Q q) {
  q = sdkcore::normalized_rotation(q);
  V v{q.x, q.y, q.z};
  if (q.w < 0)
    v = -v;
  double l = norm(v);
  return v * (l < 1e-15 ? 2 : 2 * std::atan2(l, std::abs(q.w)) / l);
}
struct Row {
  size_t i, j;
  unsigned link;
  bool angular;
  V va, vb, wa, wb, da, db;
  double inv, target, gamma, lo, hi, lambda = 0;
};
struct Reaction {
  double linear{}, angular{};
};
} // namespace
void validateRig(const State &s, const Scene &v) {
  auto &d = s.options.dynamics;
  check(d.bias >= 0 && d.bias <= 1 && d.iterations <= 64 &&
        d.links.size() <= 2048 && d.fields.size() <= v.size());
  if (!d.enabled)
    check(d.fields.empty() && d.links.empty() && s.damage.empty() &&
          !d.iterations && !d.midpoint && d.bias == .22);
  auto sane = [](V x) { check(finite(x) && norm(x) < 1e10); };
  for (auto &[id, f] : d.fields) {
    check(v[lookupId(v, id)].sphere.body.inverseMass > 0);
    for (auto x : {f.force, f.torque, f.point, f.flow, f.buoyancyCenter})
      sane(x);
    for (double t : {f.drag, f.angularDrag, f.fluidDensity, f.submergedVolume})
      check(t >= 0 && t <= 1e9);
  }
  for (auto &j : d.links) {
    auto &a = v[lookupId(v, j.a)];
    auto &b = v[lookupId(v, j.b)];
    check(j.a != j.b &&
          (a.sphere.body.inverseMass || b.sphere.body.inverseMass) &&
          unsigned(j.kind) <= 8);
    for (auto x : {j.anchorA, j.anchorB, j.axis, j.axisB, j.guideA, j.guideB,
                   j.linearLow, j.linearHigh, j.angularLow, j.angularHigh})
      sane(x);
    check(norm(j.axis) > 1e-12 && norm(j.axisB) > 1e-12);
    (void)sdkcore::normalized_rotation(j.reference);
    for (int k = 0; k < 3; k++)
      check(contact::coord(j.linearLow, k) <= contact::coord(j.linearHigh, k) &&
            contact::coord(j.angularLow, k) <=
                contact::coord(j.angularHigh, k));
    check(j.lower <= j.upper && j.cone >= 0 && j.cone <= pi &&
          std::abs(j.ratio) >= 1e-9 && std::abs(j.ratio) <= 1e6);
    for (auto x : {j.speed, j.lower, j.upper, j.rest})
      check(std::abs(x) <= 1e9);
    for (auto x : {j.damping, j.stiffness, j.drive, j.breakForce, j.breakTorque,
                   j.fatigueRate})
      check(x >= 0 && x <= 1e12);
    check(j.yieldFraction >= 0 && j.yieldFraction <= 1);
    if (j.kind == K::Pulley)
      check(j.ratio > 0 && j.rest > 0);
  }
  for (auto [k, x] : s.damage)
    check(k < d.links.size() && x > 0 && x <= 1);
}
void solve(State &s, Scene &v, const Config &cfg, double h) {
  const auto &d = s.options.dynamics;
  std::vector<Row> rows;
  rows.reserve(d.links.size() * 7);
  std::vector<Reaction> reaction(d.links.size());
  auto mass = [&](size_t k) { return v[k].sphere.body.inverseMass; };
  auto turns = [&](size_t k) {
    return mass(k) && cfg.solver.backend != Mode::V1 &&
           contact::collider(s.options, v[k].sphere.id).shape != Shape::Box;
  };
  auto tensor = [&](size_t k, V p) {
    return turns(k) ? sdkcore::inverse_inertia_world(
                          v[k].inertia, v[k].angular.orientation, p)
                    : V{};
  };
  for (unsigned slot = 0; slot < d.links.size(); slot++) {
    if (broken(s, slot))
      continue;
    const auto &link = d.links[slot];
    auto kind = link.kind;
    size_t i = lookupId(v, link.a), j = lookupId(v, link.b);
    auto &a = v[i], &b = v[j];
    auto ra = rotate(a, link.anchorA), rb = rotate(b, link.anchorB);
    auto dx = (pos(b) - pos(a)) + (rb - ra);
    V axis = unit(rotate(a, link.axis));
    V t = unit(cross(axis, std::abs(axis.z) < .8 ? V{0, 0, 1} : V{0, 1, 0}));
    V basis[]{axis, t, cross(axis, t)};
    auto add = [&](bool angular, V va, V vb, V wa, V wb, double target,
                   double gamma = 0, double lo = -inf, double hi = inf) {
      if (!turns(i))
        wa = {};
      if (!turns(j))
        wb = {};
      auto da = tensor(i, wa), db = tensor(j, wb);
      double w = mass(i) * dot(va, va) + mass(j) * dot(vb, vb) + dot(wa, da) +
                 dot(wb, db);
      if (w == 0)
        return;
      check(w > 0 && std::isfinite(w + gamma) && std::isfinite(target));
      rows.push_back({i, j, slot, angular, va, vb, wa, wb, da, db,
                      1 / (w + gamma), target, gamma, lo, hi});
    };
    auto constraint = [&](V n, bool angular, double target, double soft = 0,
                          double low = -inf, double high = inf) {
      if (angular)
        add(true, {}, {}, -n, n, target, soft, low, high);
      else
        add(false, -n, n, -cross(ra, n), cross(rb, n), target, soft, low, high);
    };
    auto limit = [&](V n, bool angular, double q, double low, double high) {
      if (low == high) {
        constraint(n, angular, (low - q) * d.bias / h);
        return;
      }
      // Permit free motion up to the next limit. Outside the interval
      // correct a bounded fraction of error at each substep.
      constraint(n, angular, (low - q) * (q < low ? d.bias : 1.) / h, 0, 0,
                 inf);
      constraint(n, angular, (high - q) * (q > high ? d.bias : 1.) / h, 0, -inf,
                 0);
    };
    if (kind == K::Gear) {
      add(true, {}, {}, axis, unit(rotate(b, link.axisB)) * link.ratio,
          link.speed, 0, link.drive ? -h * link.drive : -inf,
          link.drive ? h * link.drive : inf);
      continue;
    }
    if (kind == K::Pulley) {
      V la = pos(a) + ra - link.guideA, lb = pos(b) + rb - link.guideB;
      double length = norm(la) + link.ratio * norm(lb);
      V u = unit(la), w = unit(lb) * link.ratio;
      add(false, u, w, cross(ra, u), cross(rb, w),
          (link.rest - length) * (length > link.rest ? d.bias : 1.) / h, 0,
          -inf, 0);
      continue;
    }
    bool slider = kind == K::Slider || kind == K::Suspension;
    V local[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (unsigned k = 0; k < 3; k++) {
      bool six = kind == K::SixAxis;
      auto n = six ? rotate(a, local[k]) : basis[k];
      double dist = dot(dx, n);
      if (slider && k == 0) {
        if (kind == K::Suspension && (link.stiffness || link.damping)) {
          double soft = 1 / (h * (link.damping + h * link.stiffness));
          constraint(n, false, (link.rest - dist) * link.stiffness * h * soft,
                     soft);
        }
        if (link.drive)
          constraint(n, false, link.speed, 0, -link.drive * h, link.drive * h);
        limit(n, false, dist, link.lower, link.upper);
      } else if (six)
        limit(n, false, dist, contact::coord(link.linearLow, k),
              contact::coord(link.linearHigh, k));
      else
        constraint(n, false, -d.bias * dist / h);
    }
    if (kind == K::Socket || (!turns(i) && !turns(j)))
      continue;
    auto qa = sdkcore::normalized_rotation(a.angular.orientation),
         qb = sdkcore::normalized_rotation(b.angular.orientation);
    Q rel = mulQ(mulQ(conj(qa), qb),
                 conj(sdkcore::normalized_rotation(link.reference)));
    if (kind == K::Hinge || kind == K::ConeTwist) {
      auto u = unit(link.axis);
      V proj = u * dot(V{rel.x, rel.y, rel.z}, u);
      Q twist =
          std::hypot(rel.w, norm(proj)) < 1e-14
              ? Q{}
              : sdkcore::normalized_rotation({rel.w, proj.x, proj.y, proj.z});
      V swing = rotate(a, logQ(mulQ(rel, conj(twist))));
      if (kind == K::Hinge || link.cone == 0) {
        for (unsigned k = 1; k < 3; k++)
          constraint(basis[k], true, -d.bias * dot(swing, basis[k]) / h);
      } else if (norm(swing) > 1e-12) {
        double angle = norm(swing);
        constraint(unit(swing), true,
                   (link.cone - angle) * (angle > link.cone ? d.bias : 1.) / h,
                   0, -inf, 0);
      }
      if (link.drive)
        constraint(axis, true, link.speed, 0, -link.drive * h, link.drive * h);
      limit(axis, true, dot(logQ(twist), u), link.lower, link.upper);
    } else {
      auto angle = logQ(rel);
      for (unsigned k = 0; k < 3; k++) {
        auto n = rotate(a, local[k]);
        double x = contact::coord(angle, k);
        if (kind == K::SixAxis)
          limit(n, true, x, contact::coord(link.angularLow, k),
                contact::coord(link.angularHigh, k));
        else
          constraint(n, true, -d.bias * x / h);
      }
    }
  }
  auto count = d.iterations ? d.iterations : cfg.solver.iterations;
  s.last.rigidRows += unsigned(rows.size());
  for (unsigned k = 0; k < count && !rows.empty(); k++) {
    ++s.last.rigidSweeps;
    bool changed = false;
    for (auto &z : rows) {
      auto &a = v[z.i];
      auto &b = v[z.j];
      auto &va = a.sphere.body.velocity;
      auto &vb = b.sphere.body.velocity;
      auto &wa = a.angular.velocity;
      auto &wb = b.angular.velocity;
      double speed = (mass(z.i) ? dot(z.va, va) + dot(z.wa, wa) : 0) +
                     (mass(z.j) ? dot(z.vb, vb) + dot(z.wb, wb) : 0);
      double delta = (z.target - speed - z.gamma * z.lambda) * z.inv;
      check(std::isfinite(delta));
      double impulse = std::clamp(z.lambda + delta, z.lo, z.hi);
      delta = impulse - z.lambda;
      if (!delta)
        continue;
      changed = true;
      z.lambda = impulse;
      if (mass(z.i)) {
        va = va + z.va * (mass(z.i) * delta);
        wa = wa + z.da * delta;
      }
      if (mass(z.j)) {
        vb = vb + z.vb * (mass(z.j) * delta);
        wb = wb + z.db * delta;
      }
    }
    if (!changed)
      break;
  }
  for (auto &z : rows) {
    auto &r = reaction[z.link];
    auto &value = z.angular ? r.angular : r.linear;
    value = std::hypot(value, z.lambda / h);
  }
  for (unsigned k = 0; k < reaction.size(); k++) {
    if (broken(s, k))
      continue;
    auto &j = d.links[k];
    auto [f, t] = reaction[k];
    s.last.peakForce = std::max(s.last.peakForce, f);
    s.last.peakTorque = std::max(s.last.peakTorque, t);
    double load = std::max(j.breakForce ? f / j.breakForce : 0.,
                           j.breakTorque ? t / j.breakTorque : 0.);
    if (load >= 1)
      s.damage[k] = 1;
    else if (load > j.yieldFraction && j.fatigueRate > 0)
      s.damage[k] = std::min(1., s.damage[k] + h * j.fatigueRate *
                                                   (load - j.yieldFraction) /
                                                   (1 - j.yieldFraction));
    if (broken(s, k))
      ++s.last.fractures;
  }
}
} // namespace mtb::physics45::advanced::rigid
