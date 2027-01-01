// © 2026 MTBSTUDIOX
#include "ccd.hpp"
#include "contact.hpp"
#include "sphere_box_toi.hpp"
namespace mtb::physics45::advanced::contact {
using sdkcore::precise::area;
using sdkcore::precise::dot3;
std::optional<CastHit> cast(V p, V v, double r, const Body &b,
                            const Collider &g) {
  check(finite(p) && finite(v) && r >= 0 && r <= 1e9 && finite(p + v));
  std::optional<CastHit> best;
  auto accept = [&](double t, V n) {
    if (!(t >= 0 && t <= 1) || (best && t >= best->time))
      return;
    if (norm(n) == 0)
      n = norm(v) > 0 ? -v : V{0, 1, 0};
    n = unit(n);
    best = CastHit{t, n, p + v * t - n * r, b.sphere.id};
  };
  auto round = [&](V center, double rad) {
    V d = p - center;
    if (rad > 0) {
      auto t = sdkcore::sphere_toi(d, v, rad * .5, {}, {}, rad * .5, 1.);
      if (t)
        accept(*t, d + v * (*t));
    }
  };
  auto edge = [&](V a, V z, double rad) {
    round(a, rad);
    round(z, rad);
    V d = z - a;
    double len = norm(d);
    if (!len || rad == 0)
      return;
    d = unit(d);
    V u = p - a;
    V q = u - d * dot3(u, d), w = v - d * dot3(v, d);
    auto t = sdkcore::sphere_toi(q, w, rad * .5, {}, {}, rad * .5, 1.);
    if (t) {
      double s = dot3(u + v * (*t), d);
      if (s >= 0 && s <= len)
        accept(*t, q + w * (*t));
    }
  };
  auto tri = [&](V a, V y, V z) {
    V n = area(y - a, z - a);
    if (!norm(n))
      return;
    n = unit(n);
    V q = closest(p, a, y, z);
    if (norm(p - q) <= r) {
      accept(0, p - q);
      return;
    }
    double h = dot3(n, p - a), rate = dot3(n, v);
    if (h < 0) {
      n = -n;
      h = -h;
      rate = -rate;
    }
    if (rate < 0) {
      double t = (r - h) / rate;
      if (t >= 0 && t <= 1) {
        V c = p + v * t - n * r;
        V face = area(y - a, z - a);
        if (dot3(face, area(y - a, c - a)) >= 0 &&
            dot3(face, area(z - y, c - y)) >= 0 &&
            dot3(face, area(a - z, c - z)) >= 0)
          accept(t, n);
      }
    }
    if (r > 0) {
      edge(a, y, r);
      edge(y, z, r);
      edge(z, a, r);
    }
  };
  switch (g.shape) {
  case Shape::Sphere:
    round(pos(b), r + b.sphere.radius);
    break;
  case Shape::Capsule: {
    auto d = rotate(b, {0, g.segment, 0});
    edge(pos(b) - d, pos(b) + d, r + b.sphere.radius);
    break;
  }
  case Shape::Box:
  case Shape::OrientedBox: {
    bool spin = g.shape == Shape::OrientedBox;
    V u = p - pos(b), d = v;
    if (spin) {
      u = rotate(b, u, true);
      d = rotate(b, d, true);
    }
    V h = g.half;
    if (r > 0) {
      sdkcore::SphereBody s{1, {u, d, 1}, r, {}};
      sdkcore::BoxBody a{2, {{}, {}, 0}, h, {}};
      auto t = sdkcore::sphere_box_toi(s, a, 1);
      if (!t)
        break;
      s.body.position = u + d * (*t);
      auto n = -sdkcore::sphere_box_contact(s, a).normal;
      accept(*t, spin ? rotate(b, n) : n);
    } else {
      double lo = 0, hi = 1;
      V n{};
      const V axes[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
      for (int i = 0; i < 3; i++) {
        double w = coord(d, i), a = coord(u, i), e = coord(h, i);
        if (w == 0) {
          if (std::abs(a) > e)
            return {};
          continue;
        }
        double x = (-e - a) / w, y = (e - a) / w;
        if (x > y)
          std::swap(x, y);
        if (x >= lo) {
          lo = x;
          n = axes[i] * std::copysign(1., -w);
        }
        hi = std::min(hi, y);
        if (lo > hi)
          return {};
      }
      accept(lo, spin ? rotate(b, n) : n);
    }
    break;
  }
  case Shape::Compound: {
    for (auto &part : g.parts) {
      auto [z, c] = child(b, part);
      auto t = cast(p, v, r, z, c);
      if (t)
        accept(t->time, t->normal);
    }
    break;
  }
  case Shape::Mesh: {
    check(g.vertices.size() % 3 == 0);
    auto point = [&](size_t i) { return pos(b) + rotate(b, g.vertices[i]); };
    for (size_t i = 0; i < g.vertices.size(); i += 3)
      tri(point(i), point(i + 1), point(i + 2));
    break;
  }
  case Shape::Hull: {
    // Enumerate only supporting faces of the bounded vertex cloud.
    check(g.vertices.size() >= 4 && g.vertices.size() <= 64);
    std::vector<V> vert;
    for (auto q : g.vertices)
      vert.push_back(pos(b) + rotate(b, q));
    bool inside = true, any = false;
    for (size_t i = 0; i < vert.size(); i++)
      for (size_t j = i + 1; j < vert.size(); j++)
        for (size_t k = j + 1; k < vert.size(); k++) {
          V a = vert[i], x = vert[j], z = vert[k];
          V n = area(x - a, z - a);
          if (norm(n) == 0)
            continue;
          n = unit(n);
          bool plus = false, minus = false;
          for (auto q : vert) {
            double d = dot3(n, q - a);
            plus |= d > 1e-11;
            minus |= d < -1e-11;
            if (plus && minus)
              break;
          }
          if (plus == minus)
            continue;
          any = true;
          inside &= dot3(n, p - a) * (plus ? -1. : 1.) <= 0;
          tri(a, x, z);
        }
    if (inside && any)
      accept(0, -v);
    break;
  }
  default:
    check(false);
  }
  return best;
}
std::optional<CastHit> query(const Scene &v, const Setup &o, V p, V d,
                             double radius, unsigned mask, Id skip,
                             bool triggers) {
  check(finite(p) && finite(d) && radius >= 0 && radius <= 1e9);
  std::optional<CastHit> best;
  for (auto &b : v) {
    auto id = b.sphere.id;
    auto rule = surface(o, id);
    if (id == skip || !(mask & rule.layer) || (!triggers && rule.trigger))
      continue;
    auto h = cast(p, d, radius, b, collider(o, id));
    if (h &&
        (!best || std::tie(h->time, h->id) < std::tie(best->time, best->id)))
      best = h;
  }
  return best;
}
} // namespace mtb::physics45::advanced::contact
