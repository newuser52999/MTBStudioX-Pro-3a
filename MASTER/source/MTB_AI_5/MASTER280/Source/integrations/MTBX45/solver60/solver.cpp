// © 2026 MTBSTUDIOX
#include "contact.hpp"
#include "continuous_scene.hpp"
#include "network.hpp"
#include "rigid.hpp"
#include <array>
#include <set>
#include <span>
namespace mtb::physics45::advanced {
namespace sc = sdkcore;
#include "geo17.inc"
namespace {
using Pair = std::pair<size_t, size_t>;
void require(bool ok) {
  if (!ok)
    throw std::invalid_argument("MTBX solver envelope");
}
bool sane(V a) { return finite(a) && norm(a) < 1e12; }
size_t index(const Scene &v, Id id) {
  auto i = std::lower_bound(v.begin(), v.end(), id,
                            [](auto &b, Id key) { return b.sphere.id < key; });
  require(i != v.end() && i->sphere.id == id);
  return size_t(i - v.begin());
}
const Collider &shape(const State &s, const Body &b) {
  return contact::collider(s.options, b.sphere.id);
}
double mass(const Body &b) { return b.sphere.body.inverseMass; }
bool spin(const Config &c, const Collider &g) {
  return c.solver.backend != Mode::V1 && g.shape != Shape::Box;
}
double extent(const Body &b, const Collider &g) {
  if (g.shape == Shape::Compound) {
    double e = INFINITY;
    for (auto &p : g.parts)
      e = std::min(e, p.shape == Shape::Box || p.shape == Shape::OrientedBox
                          ? std::min({p.half.x, p.half.y, p.half.z})
                          : p.radius);
    return e;
  }
  switch (g.shape) {
  case Shape::Box:
  case Shape::OrientedBox:
    return std::min({g.half.x, g.half.y, g.half.z});
  default:
    return b.sphere.radius;
  }
}
using contact::overlap;
std::vector<Pair> pairs(const Scene &v, State &state, contact::Tree &tree,
                        double swept = 0) {
  struct Bound {
    double lo, hi;
    size_t i;
  };
  std::vector<sc::ExpandedBounds> all;
  std::vector<Bound> order;
  all.reserve(v.size());
  order.reserve(v.size());
  for (auto &b : v) {
    auto a = bounds(b, shape(state, b));
    if (swept && mass(b)) {
      auto d = b.sphere.body.velocity * swept;
      a = contact::mergeBounds(a, {a.lo + d, a.hi + d});
    }
    require(finite(a.lo) && finite(a.hi));
    all.push_back(a);
  }
  auto &opt = state.options.contact;
  std::vector<Pair> result;
  if (opt.broad == Broad::Tree) {
    tree.refit(all);
    result = tree.query(all);
  } else if (opt.broad == Broad::Grid)
    result = contact::grid(all, opt.cell, state.last);
  else {
    double width = -1;
    unsigned axis = 0;
    for (unsigned k = 0; k < 3; ++k) {
      double lo = INFINITY, hi = -INFINITY;
      for (auto &b : v) {
        double x = sc::component(pos(b), k);
        lo = std::min(lo, x);
        hi = std::max(hi, x);
      }
      if (hi - lo > width) {
        width = hi - lo;
        axis = k;
      }
    }
    for (size_t i = 0; i < all.size(); ++i)
      order.push_back(
          {sc::component(all[i].lo, axis), sc::component(all[i].hi, axis), i});
    std::sort(order.begin(), order.end(), [](auto a, auto b) {
      return std::tie(a.lo, a.i) < std::tie(b.lo, b.i);
    });
    result = sc::sorted_pairs(order);
  }
  result.erase(
      std::remove_if(
          result.begin(), result.end(),
          [&](Pair p) {
            auto [i, j] = p;
            return (!mass(v[i]) && !mass(v[j])) || !overlap(all[i], all[j]) ||
                   (!opt.surfaces.empty() &&
                    !contact::permit(
                        contact::surface(state.options, v[i].sphere.id),
                        contact::surface(state.options, v[j].sphere.id)));
          }),
      result.end());
  state.last.candidates += unsigned(result.size());
  return result;
}
geo::Body view(const Body &b, bool turn) {
  // A manifold changes velocities only. Cache R I^-1 R^T once per view.
  geo::Body x{mass(b) ? b.sphere.body.velocity : V{},
              turn && mass(b) ? b.angular.velocity : V{},
              mass(b),
              {},
              turn};
  if (turn && mass(b)) {
    unsigned i = 0;
    for (V axis : {V{1, 0, 0}, V{0, 1, 0}, V{0, 0, 1}})
      x.columns[i++] =
          sc::inverse_inertia_world(b.inertia, b.angular.orientation, axis);
  }
  return x;
}
void commit(Body &b, const geo::Body &x) {
  if (mass(b)) {
    b.sphere.body.velocity = x.velocity;
    if (x.spin)
      b.angular.velocity = x.angular;
  }
}
std::vector<V> witnesses(const Body &a, const Collider &x, const Body &b,
                         const Collider &y, Hit h) {
  auto n = h.normal;
  auto u = pos(a) + support(a, x, n), v = pos(b) + support(b, y, -n);
  if (x.shape == Shape::Box && y.shape == Shape::Box) {
    auto p = bounds(a, x), q = bounds(b, y);
    V lo{std::max(p.lo.x, q.lo.x), std::max(p.lo.y, q.lo.y),
         std::max(p.lo.z, q.lo.z)};
    V hi{std::min(p.hi.x, q.hi.x), std::min(p.hi.y, q.hi.y),
         std::min(p.hi.z, q.hi.z)};
    V mid = (lo + hi) * .5;
    if (n.x)
      return {{mid.x, lo.y, lo.z},
              {mid.x, hi.y, lo.z},
              {mid.x, lo.y, hi.z},
              {mid.x, hi.y, hi.z}};
    if (n.y)
      return {{lo.x, mid.y, lo.z},
              {hi.x, mid.y, lo.z},
              {lo.x, mid.y, hi.z},
              {hi.x, mid.y, hi.z}};
    return {{lo.x, lo.y, mid.z},
            {hi.x, lo.y, mid.z},
            {lo.x, hi.y, mid.z},
            {hi.x, hi.y, mid.z}};
  }
  if (x.shape == Shape::Sphere)
    return {u - n * (h.depth * .5)};
  if (y.shape == Shape::Sphere)
    return {v + n * (h.depth * .5)};
  return {(u + v) * .5};
}
void respond(Body &a, Body &b, Hit h, const Config &c, State &s,
             std::map<Key, Impulse> &next, bool warm = true) {
  auto &x = shape(s, a);
  auto &y = shape(s, b);
  auto l = view(a, spin(c, x)), r = view(b, spin(c, y));
  auto &ext = s.options.contact;
  auto mat = contact::material(contact::surface(s.options, a.sphere.id),
                               contact::surface(s.options, b.sphere.id), c);
  std::vector<V> points;
  auto like = [](Shape g) {
    return g == Shape::Box || g == Shape::OrientedBox;
  };
  if (h.located)
    points.push_back(h.point);
  else if (ext.enabled && like(x.shape) && like(y.shape))
    points = contact::clip(a, x, b, y, h);
  if (points.empty())
    points = witnesses(a, x, b, y, h);
  bool used[4]{};
  std::array<geo::Contact, 4> contacts{};
  for (size_t i = 0; i < points.size(); ++i) {
    auto &z = contacts[i];
    z.id = i;
    z.ra = points[i] - pos(a);
    z.rb = points[i] - pos(b);
    z.n = h.normal;
    z.depth = h.depth;
    auto it = s.impulses.find(Key{a.sphere.id, b.sphere.id, i});
    if (ext.enabled && warm) {
      double best = std::max(1e-6, .05 * std::min(extent(a, x), extent(b, y)));
      it = s.impulses.end();
      size_t slot = 0;
      for (size_t k = 0; k < 4; k++) {
        if (used[k])
          continue;
        auto old = s.impulses.find(Key{a.sphere.id, b.sphere.id, k});
        if (old == s.impulses.end())
          break;
        if (dot(old->second.direction, h.normal) <= .99)
          continue;
        // Projection moves a witness along the normal even with zero
        // sliding. Match tangent drift separately from normal separation.
        V da = z.ra - rotate(a, old->second.localA);
        V db = z.rb - rotate(b, old->second.localB);
        double na = dot(da, h.normal), nb = dot(db, h.normal);
        if (std::abs(na) + std::abs(nb) >
            .5 * std::min(extent(a, x), extent(b, y)))
          continue;
        double e = norm(da - h.normal * na) + norm(db - h.normal * nb);
        if (e < best) {
          best = e;
          slot = k;
          it = old;
        }
      }
      if (it != s.impulses.end()) {
        used[slot] = true;
        ++s.last.refreshed;
      }
    }
    if (warm && s.options.warm && it != s.impulses.end() &&
        dot(it->second.direction, h.normal) > .99) {
      z.normal = it->second.normal * s.options.warm;
      z.friction = it->second.tangent * s.options.warm;
      ++s.last.warmPoints;
    }
  }
  require(geo::manifold(l, r, {contacts.data(), points.size()}, mat.first,
                        mat.second, c.solver.iterations));
  commit(a, l);
  commit(b, r);
  auto d = h.normal * (std::max(0., h.depth - ext.slop) * ext.correction /
                       (mass(a) + mass(b)));
  a.sphere.body.position = pos(a) - d * mass(a);
  b.sphere.body.position = pos(b) + d * mass(b);
  for (size_t i = 0; i < points.size(); ++i) {
    const auto &z = contacts[i];
    require(next.size() < 32768);
    next.emplace(Key{a.sphere.id, b.sphere.id, i},
                 Impulse{z.n, z.normal, z.friction,
                         ext.enabled ? rotate(a, z.ra, true) : V{},
                         ext.enabled ? rotate(b, z.rb, true) : V{}});
    ++s.last.points;
  }
}
#include "events.inc"
void motor(Body &a, Body &b, const Joint &j, double dt, const State &state,
           const Config &c) {
  V n = unit(j.axis);
  auto l = view(a, spin(c, shape(state, a))),
       r = view(b, spin(c, shape(state, b)));
  auto u = geo::inertia(l, n), v = geo::inertia(r, n);
  double k = dot(n, u + v);
  if (k <= 0)
    return;
  double cap = dt * j.maxTorque;
  double torque =
      std::clamp((j.speed - dot(n, r.angular - l.angular)) / k, -cap, cap);
  if (l.spin && mass(a))
    a.angular.velocity = l.angular - u * torque;
  if (r.spin && mass(b))
    b.angular.velocity = r.angular + v * torque;
}
// XPBD multiplier update from V10, projected on the constrained degrees of
// freedom.
void joints(Scene &v, State &state, double dt, const Config &c) {
  auto &links = state.options.joints;
  if (links.empty())
    return;
  std::vector<double> lambda(links.size());
  std::vector<V> start;
  for (auto &b : v)
    start.push_back(pos(b));
  std::vector<Pair> rows;
  for (auto &j : links) {
    size_t a = index(v, j.a), b = index(v, j.b);
    rows.emplace_back(a, b);
    if (j.kind == JointKind::Motor)
      motor(v[a], v[b], j, dt, state, c);
  }
  // Use a coupled initial correction for networks of compliant springs.
  // Keep the sequential nonlinear XPBD polish and the same multipliers.
  if (links.size() > 1 && std::all_of(links.begin(), links.end(), [](auto &j) {
        return j.kind == JointKind::Spring && j.compliance > 0;
      })) {
    std::vector<network::Row> net;
    net.reserve(links.size());
    std::vector<double> inv;
    inv.reserve(v.size());
    for (auto &b : v)
      inv.push_back(mass(b));
    for (size_t i = 0; i < links.size(); i++) {
      auto &j = links[i];
      auto [p, q] = rows[i];
      auto d = (start[q] - start[p]) +
               (rotate(v[q], j.anchorB) - rotate(v[p], j.anchorA));
      double l = norm(d);
      if (l <= 1e-14)
        break;
      net.push_back({p, q, d * (1 / l), j.compliance / (dt * dt), j.rest - l});
    }
    auto fit =
        net.size() == links.size()
            ? network::solve(net, inv, std::min(64u, 2u * c.solver.iterations))
            : std::nullopt;
    if (fit) {
      std::vector<V> delta(v.size());
      for (size_t i = 0; i < net.size(); i++) {
        auto &a = net[i];
        auto f = a.n * fit->lambda[i];
        delta[a.a] = delta[a.a] - f * inv[a.a];
        delta[a.b] = delta[a.b] + f * inv[a.b];
      }
      // Abandon the linearisation if actual nonlinear residuals grow.
      double old = 0, now = 0;
      for (size_t i = 0; i < net.size(); i++) {
        auto &a = net[i];
        auto &j = links[i];
        auto d = (start[a.b] - start[a.a]) +
                 (rotate(v[a.b], j.anchorB) - rotate(v[a.a], j.anchorA)) +
                 (delta[a.b] - delta[a.a]);
        double e =
            std::abs(std::fma(a.compliance, fit->lambda[i], norm(d) - j.rest));
        if (!std::isfinite(e)) {
          now = INFINITY;
          break;
        }
        old = std::max(old, std::abs(a.rhs));
        now = std::max(now, e);
      }
      if (now <= old) {
        lambda = std::move(fit->lambda);
        state.last.networkSteps += fit->iterations;
        for (size_t i = 0; i < v.size(); i++)
          if (inv[i])
            v[i].sphere.body.position = start[i] + delta[i];
      } else
        ++state.last.networkFallbacks;
    } else
      ++state.last.networkFallbacks;
  }
  for (unsigned k = 0; k < c.solver.iterations; ++k)
    for (size_t i = 0; i < links.size(); ++i) {
      auto &j = links[i];
      if (j.kind == JointKind::Motor)
        continue;
      auto [p, q] = rows[i];
      auto &a = v[p];
      auto &b = v[q];
      double w = mass(a) + mass(b);
      if (w == 0)
        continue;
      V d = (pos(b) - pos(a)) + (rotate(b, j.anchorB) - rotate(a, j.anchorA));
      double l = norm(d), error = l - (j.kind == JointKind::Ball ? 0 : j.rest);
      V n = l > 1e-14 ? d * (1 / l) : V{1, 0, 0};
      const double alpha = j.compliance / (dt * dt);
      double next =
          lambda[i] + std::fma(-alpha, lambda[i], -error) / (w + alpha);
      if (j.kind == JointKind::Rope)
        next = std::min(0., next);
      V corr = n * (next - lambda[i]);
      lambda[i] = next;
      a.sphere.body.position = pos(a) - corr * mass(a);
      b.sphere.body.position = pos(b) + corr * mass(b);
      ++state.last.rows;
    }
  for (size_t i = 0; i < v.size(); ++i)
    if (mass(v[i]))
      v[i].sphere.body.velocity =
          v[i].sphere.body.velocity + (pos(v[i]) - start[i]) * (1 / dt);
  for (size_t i = 0; i < links.size(); ++i) {
    const auto &j = links[i];
    if (j.kind == JointKind::Motor || !j.damping)
      continue;
    auto [p, q] = rows[i];
    auto &a = v[p];
    auto &b = v[q];
    double w = mass(a) + mass(b);
    V d = (pos(b) - pos(a)) + (rotate(b, j.anchorB) - rotate(a, j.anchorA));
    if (!w || (j.kind == JointKind::Rope && norm(d) < j.rest))
      continue;
    V dv = b.sphere.body.velocity - a.sphere.body.velocity;
    if (j.kind != JointKind::Ball) {
      if (norm(d) < 1e-12)
        continue;
      auto n = unit(d);
      dv = n * dot(dv, n);
    }
    V jv = dv * ((-std::expm1(-dt * j.damping)) / w);
    a.sphere.body.velocity = a.sphere.body.velocity + jv * mass(a);
    b.sphere.body.velocity = b.sphere.body.velocity - jv * mass(b);
  }
}
void sleep(State &state, Scene &v, const sc::ContactCache &cache,
           const Config &c) {
  std::array<bool, Runtime::max_bodies> dyn{};
  for (size_t i = 0; i < v.size(); ++i)
    dyn[i] = mass(v[i]) > 0;
  std::vector<islands::Edge> edges;
  for (auto &j : state.options.joints)
    edges.push_back({index(v, j.a), index(v, j.b)});
  auto &rig = state.options.dynamics;
  for (unsigned k = 0; k < rig.links.size(); k++) {
    auto &j = rig.links[k];
    if (!rigid::broken(state, k))
      edges.push_back({index(v, j.a), index(v, j.b)});
  }
  cache.visit_ages(
      [&](Id a, Id b, Id) { edges.push_back({index(v, a), index(v, b)}); });
  islands::Result groups;
  require(islands::build({dyn.data(), v.size()}, edges, groups));
  state.last.islands = unsigned(groups.count);
  auto &o = state.options;
  if (!o.sleepTicks) {
    state.quiet.clear();
    return;
  }
  std::vector<unsigned> time(v.size(), o.sleepTicks);
  for (size_t i = 0; i < v.size(); ++i)
    if (dyn[i]) {
      auto &b = v[i];
      auto root = groups.root[i];
      bool slow = norm(b.sphere.body.velocity) <= o.sleepSpeed &&
                  norm(b.angular.velocity) <= o.sleepSpeed &&
                  norm(b.sphere.force) == 0 &&
                  !rig.fields.contains(b.sphere.id);
      time[root] =
          std::min(time[root], slow ? state.quiet[b.sphere.id] + 1 : 0u);
    }
  for (size_t i = 0; i < v.size(); ++i)
    if (dyn[i]) {
      auto &b = v[i];
      unsigned t = time[groups.root[i]];
      state.quiet[b.sphere.id] = t;
      if (t >= o.sleepTicks) {
        b.sphere.body.velocity = {};
        b.angular.velocity = {};
        ++state.last.asleep;
      }
    }
  (void)c;
}
} // namespace
void validate(const State &s, const Scene &v, const Config &c) {
  auto &o = s.options;
  require(o.maxSubsteps >= 1 && o.maxSubsteps <= 64 && o.sleepTicks <= 100000 &&
          o.sleepSpeed >= 0 && o.sleepSpeed <= 1 && o.warm >= 0 && o.warm <= 1);
  require(o.joints.size() <= 4096 && o.shapes.size() <= v.size() &&
          s.impulses.size() <= 32768 && s.quiet.size() <= v.size());
  auto n = v.size();
  auto bytes = Runtime::estimate(n) + o.shapes.size() * 8192 +
               o.joints.size() * 1024 +
               std::min<size_t>(32768, 2 * n * (n ? n - 1 : 0)) * 640;
  rigid::validateRig(s, v);
  if (o.dynamics.enabled)
    bytes += o.dynamics.links.size() * 4096 + o.dynamics.fields.size() * 640 +
             v.size() * 512;
  require(bytes <= c.budget_bytes);
  contact::validateExtra(s, v, c, bytes);
  for (auto &[id, g] : o.shapes) {
    index(v, id);
    require(unsigned(g.shape) <= 6 && sane(g.half) &&
            std::min({g.half.x, g.half.y, g.half.z}) > 0 && g.segment >= 0 &&
            g.segment < 1e8);
    if (g.shape == Shape::Mesh)
      continue;
    if (g.shape != Shape::Hull) {
      require(g.vertices.empty());
      continue;
    }
    auto &h = g.vertices;
    require(h.size() >= 4 && h.size() <= 64);
    for (auto p : h)
      require(sane(p) && norm(p) < 1e7);
    bool solid = false;
    V u{}, normal{};
    for (auto p : h) {
      V d = p - h[0];
      if (norm(u) < 1e-10)
        u = d;
      else if (norm(normal) < 1e-12)
        normal = cross(u, d);
      else if (std::abs(dot(normal, d)) > 1e-12)
        solid = true;
    }
    require(solid);
  }
  for (auto &j : o.joints) {
    auto &a = v[index(v, j.a)];
    auto &b = v[index(v, j.b)];
    require(j.a != j.b && (mass(a) || mass(b)) && unsigned(j.kind) <= 4 &&
            j.rest >= 0 && j.rest < 1e8 && j.compliance >= 0 &&
            j.compliance <= 1e6 && j.damping >= 0 && j.damping <= 1e6 &&
            sane(j.axis) && sane(j.anchorA) && sane(j.anchorB) &&
            std::abs(j.speed) <= 1e8 && j.maxTorque >= 0 &&
            j.maxTorque <= 1e10);
    if (j.kind == JointKind::Motor)
      require(norm(j.axis) > 1e-10 && j.maxTorque > 0);
  }
  for (auto &[key, z] : s.impulses) {
    auto [a, b, k] = key;
    index(v, a);
    index(v, b);
    require(a < b && k < 4 && std::abs(norm(z.direction) - 1) < 1e-8 &&
            z.normal >= 0 && z.normal < 1e12 && sane(z.tangent));
  }
  for (auto [id, t] : s.quiet)
    require(mass(v[index(v, id)]) && t <= o.sleepTicks);
}
void tick(State &s, Scene &v, sc::ContactCache &cache, const Config &c,
          double dt) {
  auto &o = s.options;
  s.last = {};
  auto &rig = o.dynamics;
  if (rig.enabled)
    rigid::applyFields(s, v, c, dt);
  double minSize = INFINITY, maxTravel = 0;
  bool spheres = true, aligned = true, sphereMovers = true;
  for (auto &b : v) {
    auto &g = shape(s, b);
    spheres &= g.shape == Shape::Sphere;
    aligned &= g.shape == Shape::Sphere || g.shape == Shape::Box;
    minSize = std::min(minSize, extent(b, g));
    if (!mass(b))
      continue;
    sphereMovers &= g.shape == Shape::Sphere;
    const auto predicted =
        b.sphere.body.velocity + (c.gravity + b.sphere.force * mass(b)) * dt;
    double reach = 0;
    if (g.shape == Shape::Capsule)
      reach = g.segment;
    if (g.shape == Shape::OrientedBox)
      reach = norm(g.half);
    if (g.shape == Shape::Hull)
      for (auto z : g.vertices)
        reach = std::max(reach, norm(z));
    if (g.shape == Shape::Compound)
      for (auto &p : g.parts)
        reach =
            std::max(reach, norm(p.offset) +
                                std::max(norm(p.half), p.segment + p.radius));
    if (o.contact.enabled)
      maxTravel = std::max(maxTravel, dt * (norm(b.sphere.body.velocity) +
                                            reach * norm(b.angular.velocity)));
    maxTravel = std::max(
        maxTravel, dt * (norm(predicted) + reach * norm(b.angular.velocity)));
  }
  unsigned steps = 1;
  bool fast = c.solver.backend == Mode::V3Evolution && maxTravel > minSize * .5;
  if (fast && o.contact.enabled && o.joints.empty() && rig.links.empty() &&
      (aligned || sphereMovers)) {
    continuous80(v, s, cache, c, dt);
    sleep(s, v, cache, c);
    return;
  }
  if (fast && !o.contact.enabled && aligned && o.joints.empty() &&
      rig.links.empty()) {
    if (spheres)
      sc::step_backend(v, cache, c.gravity, dt, c.solver);
    else {
      std::vector<sc::ExpandedBody> x;
      for (auto &b : v) {
        auto &g = shape(s, b);
        if (g.shape == Shape::Sphere)
          x.emplace_back(b.sphere);
        else
          x.emplace_back(
              sc::BoxBody{b.sphere.id, b.sphere.body, g.half, b.sphere.force});
      }
      sc::step_continuous(x, cache, c.gravity, dt, c.solver.restitution,
                          c.solver.budget);
      for (size_t i = 0; i < v.size(); ++i) {
        v[i].sphere.body = std::visit(
            [](const auto &z) { return sc::expanded_base(z).body; }, x[i]);
        if (mass(v[i]) && spin(c, shape(s, v[i])))
          sc::step_gyro(v[i].angular, v[i].inertia, {}, dt);
      }
    }
    s.last.continuous = 1;
    s.last.substeps = 1;
    s.impulses.clear();
    sleep(s, v, cache, c);
    return;
  }
  if (fast) {
    double needed = std::ceil(2 * maxTravel / minSize);
    require(needed <= o.maxSubsteps);
    steps = unsigned(needed);
  }
  s.last.substeps = steps;
  double h = dt / steps;
  contact::Tree tree;
  Sensors seen;
  cache.begin();
  for (unsigned sub = 0; sub < steps; ++sub) {
    if (rig.enabled) {
      for (auto &b : v)
        if (mass(b)) {
          auto &x = b.sphere.body;
          x.velocity = x.velocity + (b.sphere.force * mass(b) + c.gravity) * h;
          require(finite(x.velocity));
        }
      if (!rig.links.empty())
        rigid::solve(s, v, c, h);
      for (auto &b : v)
        if (mass(b)) {
          b.sphere.body.position = pos(b) + b.sphere.body.velocity * h;
          if (spin(c, shape(s, b)))
            rigid::drift(b, h, rig.midpoint);
        }
    } else
      for (auto &b : v) {
        if (!mass(b))
          continue;
        auto it = s.quiet.find(b.sphere.id);
        if (o.sleepTicks && it != s.quiet.end() && it->second >= o.sleepTicks &&
            norm(b.sphere.body.velocity) == 0 &&
            norm(b.angular.velocity) == 0 && norm(b.sphere.force) == 0 &&
            norm(c.gravity) == 0)
          continue;
        sc::step(b.sphere.body, b.sphere.force, c.gravity, h);
        if (spin(c, shape(s, b)))
          sc::step_gyro(b.angular, b.inertia, {}, h);
      }
    joints(v, s, h, c);
    for (unsigned pass = 0; pass < o.contact.passes; pass++) {
      auto candidate = pairs(v, s, tree);
      std::map<Key, Impulse> next;
      for (auto [i, j] : candidate) {
        auto &a = v[i];
        auto &b = v[j];
        auto hit = collision(a, shape(s, a), b, shape(s, b));
        if (!(hit.depth > 0))
          continue;
        if (!o.contact.surfaces.empty() &&
            (contact::surface(o, a.sphere.id).trigger ||
             contact::surface(o, b.sphere.id).trigger)) {
          seen.emplace(a.sphere.id, b.sphere.id);
          require(seen.size() <= 32768);
          continue;
        }
        if (pass) {
          auto shift =
              hit.normal * (std::max(0., hit.depth - o.contact.slop) *
                            o.contact.correction / (mass(a) + mass(b)));
          a.sphere.body.position = pos(a) - shift * mass(a);
          b.sphere.body.position = pos(b) + shift * mass(b);
        } else
          respond(a, b, hit, c, s, next);
        cache.touch(a.sphere.id, b.sphere.id);
      }
      if (!pass)
        s.impulses.swap(next);
    }
  }
  updateSensors(s, seen);
  cache.end();
  sleep(s, v, cache, c);
}
} // namespace mtb::physics45::advanced
