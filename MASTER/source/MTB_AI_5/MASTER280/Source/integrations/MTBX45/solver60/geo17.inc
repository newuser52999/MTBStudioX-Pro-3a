// © 2026 MTBSTUDIOX. Adapted GEO17P manifold and deterministic island
// partition. Include inside physics45::advanced. Inertia now uses the SDK full
// tensors.
namespace geo {
struct Body {
  V velocity, angular;
  double inverse_mass;
  std::array<V, 3> columns{};
  bool spin;
};
bool valid(Body b) {
  return finite(b.velocity) && finite(b.angular) &&
         std::isfinite(b.inverse_mass) && b.inverse_mass >= 0;
}
V inertia(const Body &b, V v) {
  if (!b.inverse_mass || !b.spin)
    return {};
  return b.columns[0] * v.x + b.columns[1] * v.y + b.columns[2] * v.z;
}
V relative(const Body &a, const Body &b, V ra, V rb) {
  return b.velocity + cross(b.angular, rb) - a.velocity - cross(a.angular, ra);
}
double effective(const Body &a, const Body &b, V ra, V rb, V d) {
  V ca = cross(ra, d), cb = cross(rb, d);
  return a.inverse_mass + b.inverse_mass + dot(ca, inertia(a, ca)) +
         dot(cb, inertia(b, cb));
}
void apply(Body &a, Body &b, V ra, V rb, V p) {
  a.velocity = a.velocity - p * a.inverse_mass;
  b.velocity = b.velocity + p * b.inverse_mass;
  a.angular = a.angular - inertia(a, cross(ra, p));
  b.angular = b.angular + inertia(b, cross(rb, p));
}
struct Contact {
  V ra, rb, n;
  double depth{}, normal{};
  V friction{};
  std::uint64_t id{};
  double bounce{};
};
bool manifold(Body &a, Body &b, std::span<Contact> contacts, double mu,
              double restitution, unsigned iterations) {
  if (!std::isfinite(restitution) || restitution < 0 || restitution > 1)
    return false;
  if (&a == &b || !valid(a) || !valid(b) || contacts.size() > 4 ||
      !std::isfinite(mu) || mu < 0)
    return false;
  Body x = a, y = b;
  std::array<Contact, 4> work{};
  std::copy(contacts.begin(), contacts.end(), work.begin());
  auto active = std::span(work).first(contacts.size());
  std::sort(active.begin(), active.end(),
            [](const Contact &l, const Contact &r) { return l.id < r.id; });
  for (std::size_t i = 1; i < active.size(); ++i)
    if (active[i - 1].id == active[i].id)
      return false;
  for (auto &c : active) {
    if (!finite(c.ra) || !finite(c.rb) || !finite(c.n) ||
        std::abs(dot(c.n, c.n) - 1) > 1e-8 || !std::isfinite(c.depth) ||
        c.depth < 0 || !std::isfinite(c.normal) || c.normal < 0 ||
        !finite(c.friction))
      return false;
    double vn0 = dot(relative(a, b, c.ra, c.rb), c.n);
    if (!std::isfinite(vn0))
      return false;
    c.bounce = vn0 < -1.0 ? -restitution * vn0 : 0.0;
    c.friction = c.friction - c.n * dot(c.friction, c.n);
    double l = std::hypot(c.friction.x, c.friction.y, c.friction.z),
           cap = mu * c.normal;
    if (!std::isfinite(l) || !std::isfinite(cap))
      return false;
    if (l > cap)
      c.friction = c.friction * (cap / l);
    apply(x, y, c.ra, c.rb, c.n * c.normal + c.friction);
  }
  for (unsigned iteration = 0; iteration < iterations; ++iteration) {
    bool changed = false;
    for (auto &c : std::span(work).first(contacts.size())) {
      double k = effective(x, y, c.ra, c.rb, c.n),
             vn = dot(relative(x, y, c.ra, c.rb), c.n);
      if (!std::isfinite(k) || k <= 0 || !std::isfinite(vn))
        return false;
      // Penetration is already projected in position space. No second velocity
      // bias.
      double next = std::max(0.0, c.normal + (c.bounce - vn) / k);
      if (!std::isfinite(next))
        return false;
      changed |= next != c.normal;
      apply(x, y, c.ra, c.rb, c.n * (next - c.normal));
      c.normal = next;
      V axis = std::abs(c.n.x) < 0.8 ? V{1, 0, 0} : V{0, 1, 0};
      V t = cross(c.n, axis);
      t = t * (1 / std::sqrt(dot(t, t)));
      V u = cross(c.n, t);
      V v = relative(x, y, c.ra, c.rb);
      double kt = effective(x, y, c.ra, c.rb, t),
             ku = effective(x, y, c.ra, c.rb, u);
      if (!std::isfinite(kt) || !std::isfinite(ku) || kt <= 0 || ku <= 0 ||
          !finite(v))
        return false;
      double off = dot(cross(c.ra, t), inertia(x, cross(c.ra, u))) +
                   dot(cross(c.rb, t), inertia(y, cross(c.rb, u)));
      double scale = std::max(kt, ku), p = kt / scale, q = ku / scale,
             r = off / scale, det = p * q - r * r;
      if (!std::isfinite(det) || det <= 1e-12)
        return false;
      double vt = dot(v, t) / scale, vu = dot(v, u) / scale;
      V f = c.friction + t * ((r * vu - q * vt) / det) +
            u * ((r * vt - p * vu) / det);
      double l = std::hypot(f.x, f.y, f.z), cap = mu * next;
      if (!std::isfinite(l) || !std::isfinite(cap))
        return false;
      if (l > cap)
        f = f * (cap / l);
      changed |=
          f.x != c.friction.x || f.y != c.friction.y || f.z != c.friction.z;
      apply(x, y, c.ra, c.rb, f - c.friction);
      c.friction = f;
    }
    if (!changed)
      break;
  }
  if (!valid(x) || !valid(y))
    return false;
  a = x;
  b = y;
  for (auto &c : contacts)
    for (const auto &w : active)
      if (c.id == w.id) {
        c = w;
        break;
      }
  return true;
}
} // namespace geo
namespace islands {
constexpr std::size_t capacity = Runtime::max_bodies, none = capacity;
struct Edge {
  std::size_t a, b;
};
struct Result {
  std::array<std::size_t, capacity> root{};
  std::size_t count{};
};
bool build(std::span<const bool> dynamic, std::span<const Edge> edges,
           Result &out) {
  if (dynamic.size() > capacity)
    return false;
  Result r;
  r.root.fill(none);
  for (std::size_t i = 0; i < dynamic.size(); ++i)
    if (dynamic[i])
      r.root[i] = i;
  auto find = [&](std::size_t i) {
    while (r.root[i] != i) {
      r.root[i] = r.root[r.root[i]];
      i = r.root[i];
    }
    return i;
  };
  for (auto e : edges) {
    if (e.a >= dynamic.size() || e.b >= dynamic.size() || e.a == e.b)
      return false;
    if (!dynamic[e.a] || !dynamic[e.b])
      continue;
    auto a = find(e.a), b = find(e.b);
    if (a < b)
      r.root[b] = a;
    else
      r.root[a] = b;
  }
  for (std::size_t i = 0; i < dynamic.size(); ++i)
    if (dynamic[i]) {
      r.root[i] = find(i);
      if (r.root[i] == i)
        ++r.count;
    }
  out = r;
  return true;
}
} // namespace islands
