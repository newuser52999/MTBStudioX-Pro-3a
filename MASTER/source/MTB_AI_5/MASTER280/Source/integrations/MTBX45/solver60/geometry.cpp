// © 2026 MTBSTUDIOX
#include "contact.hpp"
#include <limits>
namespace mtb::physics45::advanced {
namespace sc = sdkcore;
V support(const Body &b, const Collider &c, V d) {
  const V q = unit(d);
  auto r = b.sphere.radius;
  if (c.shape == Shape::Sphere)
    return q * r;
  auto u = c.shape == Shape::Box ? q : rotate(b, q, true);
  auto sign = [](double v) { return v > 1e-13 ? 1. : (v < -1e-13 ? -1. : 0.); };
  if (c.shape == Shape::Capsule)
    return rotate(b, {0, c.segment * sign(u.y), 0}) + q * r;
  if (c.shape == Shape::Hull) {
    if (c.vertices.empty())
      throw std::invalid_argument("empty hull");
    auto i = std::max_element(c.vertices.begin(), c.vertices.end(),
                              [&](V x, V y) { return dot(x, u) < dot(y, u); });
    return rotate(b, *i);
  }
  V v{sign(u.x) * c.half.x, sign(u.y) * c.half.y, sign(u.z) * c.half.z};
  return c.shape == Shape::Box ? v : rotate(b, v);
}
static sc::BoxBody box(const Body &b, const Collider &g) {
  return {b.sphere.id, b.sphere.body, g.half, b.sphere.force};
}
static sc::OrientedBox ob(const Body &b, const Collider &g) {
  return {box(b, g),
          g.shape == Shape::Box ? sc::Quaternion{} : b.angular.orientation};
}
static sc::CapsuleBody cap(const Body &b, const Collider &g) {
  auto v = rotate(b, {0, g.segment, 0});
  return {b.sphere.id, b.sphere.body, -v, v, b.sphere.radius, b.sphere.force};
}
sc::ExpandedBounds bounds(const Body &b, const Collider &g) {
  if (g.shape == Shape::Compound) {
    contact::check(!g.parts.empty());
    sc::ExpandedBounds total{};
    bool initial = true;
    for (auto &part : g.parts) {
      auto [z, f] = contact::child(b, part);
      auto bb = bounds(z, f);
      total = initial ? bb : contact::mergeBounds(total, bb);
      initial = false;
    }
    return total;
  }
  switch (g.shape) {
  case Shape::Sphere:
    return sc::expanded_bounds(b.sphere);
  case Shape::Box:
    return sc::expanded_bounds(box(b, g));
  case Shape::OrientedBox:
    return sc::expanded_bounds(ob(b, g));
  case Shape::Capsule:
    return sc::expanded_bounds(cap(b, g));
  default:
    break;
  }
  V lo{}, hi{};
  bool first = true;
  for (auto v : g.vertices) {
    v = rotate(b, v) + pos(b);
    if (first) {
      lo = hi = v;
      first = false;
    }
    lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
    hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
  }
  if (first)
    throw std::invalid_argument("hull");
  return {lo, hi};
}
namespace {
using Simplex = std::vector<V>;
V perpendicular(V v) {
  auto c = cross(v, V{1, 0, 0});
  if (norm(c) < .2 * norm(v))
    c = cross(v, V{0, 1, 0});
  return c;
}
bool reduce(Simplex &s, V &d) {
  V a = s[0], b = s[1], ab = b - a, ao = -a;
  if (s.size() == 2) {
    if (dot(ab, ao) <= 0) {
      s = {a};
      d = ao;
    } else {
      d = cross(cross(ab, ao), ab);
      if (norm(d) < 1e-14)
        d = perpendicular(ab);
    }
    return false;
  }
  V c = s[2], ac = c - a, n = cross(ab, ac);
  if (s.size() == 3) {
    if (dot(cross(n, ac), ao) > 0) {
      s = dot(ac, ao) > 0 ? Simplex{a, c} : Simplex{a, b};
      return reduce(s, d);
    }
    if (dot(cross(ab, n), ao) > 0) {
      s = {a, b};
      return reduce(s, d);
    }
    if (dot(n, ao) < 0) {
      s = {a, c, b};
      d = -n;
    } else
      d = n;
    return false;
  }
  for (unsigned k = 1; k <= 3; ++k) {
    auto x = s[k], y = s[k % 3 + 1], z = s[(k + 1) % 3 + 1];
    V face = cross(x - a, y - a);
    if (dot(face, z - a) > 0)
      face = -face;
    if (dot(face, ao) > 0) {
      s = {a, x, y};
      return reduce(s, d);
    }
  }
  return true;
}
template <class F> Hit expand(Simplex v, F sample, double eps) {
  struct Face {
    int a, b, c;
    V n;
    double depth;
  };
  std::vector<Face> faces;
  auto make = [&](int a, int b, int c, int opposite = -1) {
    V n = cross(v[b] - v[a], v[c] - v[a]);
    if (norm(n) < eps * eps)
      return;
    n = unit(n);
    double h = dot(n, v[a]);
    if ((opposite >= 0 ? dot(n, v[opposite] - v[a]) > 0 : h < 0)) {
      std::swap(b, c);
      n = -n;
      h = -h;
    }
    faces.push_back({a, b, c, n, std::max(0., h)});
  };
  make(0, 1, 2, 3);
  make(0, 2, 3, 1);
  make(0, 3, 1, 2);
  make(1, 3, 2, 0);
  for (int iteration = 0;
       iteration < 96 && !faces.empty() && faces.size() < 512; ++iteration) {
    auto best =
        *std::min_element(faces.begin(), faces.end(),
                          [](auto x, auto y) { return x.depth < y.depth; });
    V p = sample(best.n);
    if (dot(p, best.n) - best.depth <= eps)
      return {best.n, best.depth};
    std::vector<std::pair<int, int>> edges;
    auto edge = [&](int a, int b) {
      auto it = std::find(edges.begin(), edges.end(), std::make_pair(b, a));
      if (it == edges.end())
        edges.emplace_back(a, b);
      else
        edges.erase(it);
    };
    faces.erase(std::remove_if(faces.begin(), faces.end(),
                               [&](auto f) {
                                 if (dot(f.n, p - v[f.a]) <= eps * .01)
                                   return false;
                                 edge(f.a, f.b);
                                 edge(f.b, f.c);
                                 edge(f.c, f.a);
                                 return true;
                               }),
                faces.end());
    if (edges.empty())
      break;
    int i = int(v.size());
    v.push_back(p);
    for (auto e : edges)
      make(e.first, e.second, i);
  }
  throw std::runtime_error("EPA did not converge");
}
Hit convex(const Body &a, const Collider &x, const Body &b, const Collider &y) {
  V delta = pos(a) - pos(b);
  double size = std::max(norm(bounds(a, x).hi - bounds(a, x).lo),
                         norm(bounds(b, y).hi - bounds(b, y).lo));
  if (!(size > 0 && std::isfinite(size)))
    throw std::invalid_argument("convex scale");
  auto sample = [&](V d) {
    return ((support(a, x, d) - support(b, y, -d)) + delta) * (1 / size);
  };
  V d = norm(delta) > 1e-12 ? -delta : V{1, .35, .61};
  Simplex s{sample(d)};
  d = -s[0];
  for (int i = 0; i < 48; ++i) {
    if (norm(d) < 1e-18)
      return {};
    d = unit(d);
    V p = sample(d);
    if (dot(p, d) <= 0)
      return {};
    for (auto z : s)
      if (norm(z - p) < 1e-13)
        throw std::runtime_error("GJK degenerate simplex");
    s.insert(s.begin(), p);
    if (reduce(s, d)) {
      auto result = expand(s, sample, 1e-10);
      result.depth *= size;
      return result;
    }
  }
  throw std::runtime_error("GJK iteration cap");
}
} // namespace
Hit collision(const Body &a, const Collider &x, const Body &b,
              const Collider &y) {
  if (x.shape == Shape::Compound) {
    Hit best{};
    for (auto &part : x.parts) {
      auto [z, g] = contact::child(a, part);
      auto h = collision(z, g, b, y);
      if (h.depth > best.depth) {
        if (!h.located) {
          h.point =
              pos(z) + support(z, g, h.normal) - h.normal * (.5 * h.depth);
          h.located = true;
        }
        best = h;
      }
    }
    return best;
  }
  if (y.shape == Shape::Compound ||
      (x.shape == Shape::Mesh && y.shape != Shape::Mesh)) {
    auto h = collision(b, y, a, x);
    h.normal = -h.normal;
    return h;
  }
  if (y.shape == Shape::Mesh) {
    contact::check(x.shape != Shape::Mesh);
    return contact::againstMesh(a, x, b, y);
  }
  if (x.shape == Shape::Hull || y.shape == Shape::Hull)
    return convex(a, x, b, y);
  auto boxlike = [](Shape k) {
    return k == Shape::Box || k == Shape::OrientedBox;
  };
  sc::BoxContact c{};
  if (boxlike(x.shape) && boxlike(y.shape))
    c = sc::oriented_contact(ob(a, x), ob(b, y));
  else if (boxlike(x.shape) ||
           (x.shape == Shape::Sphere && y.shape == Shape::Capsule)) {
    auto h = collision(b, y, a, x);
    return {-h.normal, h.depth};
  } else if (boxlike(y.shape)) {
    auto axes = sc::ob_axes(ob(b, y));
    auto z = box(b, y);
    z.body.position = {};
    V local = sc::ob_local(pos(a) - pos(b), axes);
    if (x.shape == Shape::Sphere) {
      auto sphere = a.sphere;
      sphere.body.position = local;
      c = sc::sphere_box_contact(sphere, z);
    } else {
      auto t = cap(a, x);
      t.body.position = local;
      t.a = sc::ob_local(t.a, axes);
      t.b = sc::ob_local(t.b, axes);
      c = sc::capsule_box_contact(t, z);
    }
    c.normal = sc::ob_world(c.normal, axes);
  } else if (x.shape == Shape::Capsule) {
    auto t = cap(a, x);
    if (y.shape == Shape::Capsule)
      c = sc::capsule_pair_contact(t, cap(b, y));
    else
      c = sc::capsule_sphere_contact({pos(a) + t.a, pos(a) + t.b, t.radius},
                                     b.sphere);
  } else {
    V d = pos(b) - pos(a);
    double l = norm(d);
    c = {l > 0 ? d * (1 / l) : V{1, 0, 0},
         a.sphere.radius + b.sphere.radius - l};
  }
  return c.depth > 0 ? Hit{c.normal, c.depth} : Hit{};
}
} // namespace mtb::physics45::advanced
