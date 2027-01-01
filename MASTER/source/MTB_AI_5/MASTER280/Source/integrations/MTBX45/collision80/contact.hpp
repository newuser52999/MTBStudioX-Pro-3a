// © 2026 MTBSTUDIOX
#pragma once
#include "geometry.hpp"
#include <array>
#include <span>
namespace mtb::physics45::advanced::contact {
using Bounds = sdkcore::ExpandedBounds;
using Pair = std::pair<size_t, size_t>;
using Pairs = std::vector<Pair>;
inline double coord(V v, unsigned k) { return sdkcore::component(v, k); }
inline void check(bool ok) {
  if (!ok)
    throw std::invalid_argument("MTBX contact input");
}
inline Surface surface(const Setup &o, Id id) {
  auto i = o.contact.surfaces.find(id);
  return i == o.contact.surfaces.end() ? Surface{} : i->second;
}
inline bool permit(Surface a, Surface b) {
  return (a.mask & b.layer) && (b.mask & a.layer);
}
inline const Collider &collider(const Setup &o, Id id) {
  static const Collider sphere{};
  auto it = o.shapes.find(id);
  return it == o.shapes.end() ? sphere : it->second;
}
inline std::pair<double, double> material(Surface a, Surface b,
                                          const Config &c) {
  auto value = [](double v, double fallback) { return v < 0 ? fallback : v; };
  return {std::sqrt(value(a.friction, c.solver.friction) *
                    value(b.friction, c.solver.friction)),
          std::max(value(a.restitution, c.solver.restitution),
                   value(b.restitution, c.solver.restitution))};
}
inline std::pair<Body, Collider> child(const Body &parent, const Part &p) {
  auto b = parent;
  b.sphere.body.position = pos(b) + rotate(b, p.offset);
  b.sphere.radius = p.radius;
  Collider g;
  g.shape = p.shape == Shape::Box ? Shape::OrientedBox : p.shape;
  g.half = p.half;
  g.segment = p.segment;
  return {b, g};
}
inline Bounds mergeBounds(Bounds a, Bounds b) {
  return {{std::min(a.lo.x, b.lo.x), std::min(a.lo.y, b.lo.y),
           std::min(a.lo.z, b.lo.z)},
          {std::max(a.hi.x, b.hi.x), std::max(a.hi.y, b.hi.y),
           std::max(a.hi.z, b.hi.z)}};
}
bool overlap(const Bounds &, const Bounds &);
struct Tree {
  struct Node {
    Bounds box;
    size_t a{}, b{}, leaf = SIZE_MAX;
  };
  std::vector<Node> nodes;
  void refit(std::span<const Bounds>);
  Pairs query(std::span<const Bounds>) const;
};
Pairs grid(std::span<const Bounds>, double, Diagnostics &);
Collider heightfield(unsigned width, unsigned depth, double spacing,
                     std::span<const double> heights);
V closest(V p, V a, V b, V c);
Hit againstMesh(const Body &, const Collider &, const Body &, const Collider &);
std::vector<V> clip(const Body &, const Collider &, const Body &,
                    const Collider &, Hit);
struct CastHit {
  double time{};
  V normal{}, point{};
  Id id{};
};
std::optional<CastHit> cast(V start, V delta, double radius, const Body &,
                            const Collider &);
std::optional<CastHit> query(const Scene &, const Setup &, V start, V delta,
                             double radius = 0, unsigned mask = ~0u,
                             Id ignore = 0, bool sensors = false);
void validateExtra(const State &, const Scene &, const Config &, std::uint64_t);
} // namespace mtb::physics45::advanced::contact
