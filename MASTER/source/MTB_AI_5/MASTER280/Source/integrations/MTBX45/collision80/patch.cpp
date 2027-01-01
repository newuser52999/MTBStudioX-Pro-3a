// © 2026 MTBSTUDIOX
#include "contact.hpp"
namespace mtb::physics45::advanced::contact {
using sdkcore::precise::area;
using sdkcore::precise::dot3;
Collider heightfield(unsigned w, unsigned d, double step,
                     std::span<const double> h) {
  check(w >= 2 && d >= 2 && w <= 8193 && d <= 8193 &&
        size_t(w - 1) * (d - 1) <= 8192 && step > 0 && step < 1e7 &&
        size_t(w) * d == h.size());
  Collider g;
  g.shape = Shape::Mesh;
  g.vertices.reserve(size_t(w - 1) * (d - 1) * 6);
  auto p = [&](unsigned i, unsigned j) {
    V v{i * step, h[i + j * w], j * step};
    check(finite(v));
    return v;
  };
  for (unsigned j = 1; j < d; j++)
    for (unsigned i = 1; i < w; i++) {
      auto a = p(i - 1, j - 1), b = p(i - 1, j), c = p(i, j), e = p(i, j - 1);
      g.vertices.insert(g.vertices.end(), {a, b, c, a, c, e});
    }
  return g;
}
static V segmentPoint(V p, V a, V b) {
  auto d = b - a;
  double w = dot3(d, d);
  return w > 0 ? a + d * std::clamp(dot3(p - a, d) / w, 0., 1.) : a;
}
V closest(V p, V a, V b, V c) {
  V n = area(b - a, c - a);
  double k = dot3(n, n);
  check(k > 0 && std::isfinite(k));
  auto t = p - n * (dot3(n, p - a) / k);
  if (dot3(n, area(b - a, t - a)) >= 0 && dot3(n, area(c - b, t - b)) >= 0 &&
      dot3(n, area(a - c, t - c)) >= 0)
    return t;
  V best = segmentPoint(p, a, b);
  for (auto q : {segmentPoint(p, b, c), segmentPoint(p, c, a)})
    if (norm(q - p) < norm(best - p))
      best = q;
  return best;
}
Hit againstMesh(const Body &a, const Collider &g, const Body &b,
                const Collider &mesh) {
  check(mesh.vertices.size() % 3 == 0);
  auto ab = bounds(a, g);
  Hit best{};
  for (size_t i = 0; i < mesh.vertices.size(); i += 3) {
    auto world = [&](size_t j) {
      return pos(b) + rotate(b, mesh.vertices[i + j]);
    };
    V x = world(0), y = world(1), z = world(2);
    if (!overlap(ab, mergeBounds(mergeBounds({x, x}, {y, y}), {z, z})))
      continue;
    if (g.shape == Shape::Sphere || g.shape == Shape::Capsule) {
      V axis = g.shape == Shape::Sphere ? V{} : rotate(a, {0, g.segment, 0});
      // Squared distance to a convex triangle is convex on the spine.
      // Bisect its directional derivative including endpoints.
      auto at = [&](double t) { return pos(a) + axis * t; };
      auto projection = [&](V p) { return closest(p, x, y, z); };
      double lo = -1, hi = 1;
      if (norm(axis) > 0)
        for (int k = 0; k < 50; k++) {
          double t = (lo + hi) * .5;
          V p = at(t);
          if (dot3(axis, p - projection(p)) < 0)
            lo = t;
          else
            hi = t;
        }
      V p = at((lo + hi) * .5), q = projection(p);
      double d = norm(q - p), depth = a.sphere.radius - d;
      if (depth <= best.depth)
        continue;
      V normal = unit(area(y - x, z - x));
      if (dot3(normal, pos(a) - x) > 0)
        normal = -normal;
      best = {d > 1e-13 ? unit(q - p) : normal, depth, q, true};
    } else {
      // A single triangle is a convex support set. Its Minkowski difference
      // with a full dimensional solid can enclose the origin.
      Collider face;
      face.shape = Shape::Hull;
      face.vertices = {mesh.vertices[i], mesh.vertices[i + 1],
                       mesh.vertices[i + 2]};
      auto h = collision(a, g, b, face);
      if (h.depth > best.depth) {
        h.point = closest(pos(a) + support(a, g, h.normal), x, y, z);
        h.located = true;
        best = h;
      }
    }
  }
  return best;
}
std::vector<V> clip(const Body &a, const Collider &x, const Body &b,
                    const Collider &y, Hit h) {
  using Axes = std::array<V, 3>;
  auto axes = [](const Body &b, const Collider &g) {
    Axes m{V{1, 0, 0}, V{0, 1, 0}, V{0, 0, 1}};
    if (g.shape != Shape::Box)
      for (auto &v : m)
        v = rotate(b, v);
    return m;
  };
  auto ax = axes(a, x), bx = axes(b, y);
  auto n = h.normal;
  auto face = [&](const Axes &m) {
    int k = 0;
    for (int j = 1; j < 3; j++)
      if (std::abs(dot(m[j], n)) > std::abs(dot(m[k], n)))
        k = j;
    return k;
  };
  int i = face(ax), j = face(bx);
  V u = pos(a), v = pos(b), p = x.half, q = y.half;
  if (std::abs(dot(bx[j], n)) > std::abs(dot(ax[i], n)) + 1e-12) {
    std::swap(ax, bx);
    std::swap(u, v);
    std::swap(i, j);
    std::swap(p, q);
    n = -n;
  }
  if (std::abs(dot(ax[i], n)) < 1 - 1e-9)
    return {};
  V ref = u + n * coord(p, i);
  auto center = v + bx[j] * std::copysign(coord(q, j), -dot(n, bx[j]));
  int l = (j + 1) % 3, r = (j + 2) % 3;
  V s = bx[l] * coord(q, l), t = bx[r] * coord(q, r);
  std::vector<V> polygon{center - s - t, center + s - t, center + s + t,
                         center - s + t};
  for (int k = 0; k < 3; k++)
    if (k != i)
      for (double sign : {-1., 1.}) {
        std::vector<V> cut;
        if (polygon.empty())
          return {};
        V prev = polygon.back();
        auto dist = [&](V z) {
          return dot(z - ref, ax[k]) * sign - coord(p, k);
        };
        for (auto z : polygon) {
          double d = dist(prev), e = dist(z);
          if ((d > 0) != (e > 0))
            cut.push_back(prev + (z - prev) * (d / (d - e)));
          if (e <= 0)
            cut.push_back(z);
          prev = z;
        }
        polygon.swap(cut);
      }
  std::vector<V> out;
  for (auto z : polygon) {
    double offset = dot(z - ref, n);
    if (offset > 1e-8)
      continue;
    z = z - n * (.5 * offset);
    if (std::none_of(out.begin(), out.end(),
                     [&](auto a) { return norm(a - z) < 1e-11; }))
      out.push_back(z);
  }
  // Lose the least projected area at each reduction.
  while (out.size() > 4) {
    size_t at = 0;
    double least = INFINITY;
    for (size_t i = 0; i < out.size(); i++) {
      auto m = out.size();
      double loss =
          norm(cross(out[(i + m - 1) % m] - out[i], out[(i + 1) % m] - out[i]));
      if (loss < least) {
        least = loss;
        at = i;
      }
    }
    out.erase(out.begin() + at);
  }
  return out;
}
} // namespace mtb::physics45::advanced::contact
