// © 2026 MTBSTUDIOX
#include "contact.hpp"
#include <numeric>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif
namespace mtb::physics45::advanced::contact {
namespace sc = sdkcore;
bool overlap(const sc::ExpandedBounds &a, const sc::ExpandedBounds &b) {
  if (a.lo.x > b.hi.x || b.lo.x > a.hi.x)
    return false;
#if (defined(__SSE2__) || defined(_M_X64)) && !defined(MTBX_SCALAR)
  auto yz = [](V v) { return _mm_set_pd(v.z, v.y); };
  return !_mm_movemask_pd(_mm_or_pd(_mm_cmpgt_pd(yz(a.lo), yz(b.hi)),
                                    _mm_cmpgt_pd(yz(b.lo), yz(a.hi))));
#else
  return a.lo.y <= b.hi.y && b.lo.y <= a.hi.y && a.lo.z <= b.hi.z &&
         b.lo.z <= a.hi.z;
#endif
}
void Tree::refit(std::span<const Bounds> a) {
  check(a.size() <= Runtime::max_bodies);
  if (a.empty()) {
    nodes.clear();
    return;
  }
  if (nodes.size() == 2 * a.size() - 1) {
    for (size_t i = nodes.size(); i-- > 0;) {
      auto &n = nodes[i];
      n.box = n.leaf != SIZE_MAX ? a[n.leaf]
                                 : mergeBounds(nodes[n.a].box, nodes[n.b].box);
    }
    return;
  }
  nodes.clear();
  nodes.reserve(2 * a.size());
  std::vector<size_t> order(a.size());
  std::iota(order.begin(), order.end(), 0);
  auto build = [&](auto &self, size_t l, size_t r) -> size_t {
    auto at = nodes.size();
    Bounds box = a[order[l]];
    for (size_t i = l + 1; i < r; ++i)
      box = mergeBounds(box, a[order[i]]);
    nodes.push_back({box});
    if (r - l == 1) {
      nodes[at].leaf = order[l];
      return at;
    }
    V span = box.hi - box.lo;
    unsigned k = span.x >= span.y ? 0 : 1;
    if (span.z > coord(span, k))
      k = 2;
    size_t mid = (l + r) / 2;
    auto key = [&](size_t i) {
      return std::pair{coord(a[i].lo + a[i].hi, k), i};
    };
    std::nth_element(order.begin() + l, order.begin() + mid, order.begin() + r,
                     [&](size_t i, size_t j) { return key(i) < key(j); });
    nodes[at].a = self(self, l, mid);
    nodes[at].b = self(self, mid, r);
    return at;
  };
  build(build, 0, a.size());
}
Pairs Tree::query(std::span<const Bounds> a) const {
  check(nodes.size() == (a.empty() ? 0 : 2 * a.size() - 1));
  Pairs out;
  for (size_t i = 0; i < a.size(); ++i) {
    auto visit = [&](auto &self, size_t k) -> void {
      const auto &n = nodes[k];
      if (!overlap(a[i], n.box))
        return;
      if (n.leaf != SIZE_MAX) {
        if (i < n.leaf)
          out.emplace_back(i, n.leaf);
        return;
      }
      self(self, n.a);
      self(self, n.b);
    };
    visit(visit, 0);
  }
  std::sort(out.begin(), out.end());
  return out;
}
Pairs grid(std::span<const Bounds> a, double cell, Diagnostics &stats) {
  check(cell >= 1e-6 && cell <= 1e9 && a.size() <= Runtime::max_bodies);
  using Key3 = std::array<long long, 3>;
  struct Entry {
    Key3 key;
    size_t i;
  };
  std::vector<Entry> cells;
  auto fallback = [&]() {
    Tree t;
    t.refit(a);
    ++stats.gridFallback;
    return t.query(a);
  };
  for (size_t i = 0; i < a.size(); i++) {
    Key3 lo, hi;
    size_t count = 1;
    for (int k = 0; k < 3; ++k) {
      double x = std::floor(coord(a[i].lo, k) / cell),
             y = std::floor(coord(a[i].hi, k) / cell);
      if (!(x >= -1e15 && y <= 1e15 && x <= y && y - x <= 63))
        return fallback();
      lo[k] = static_cast<long long>(x);
      hi[k] = static_cast<long long>(y);
      count *= size_t(hi[k] - lo[k] + 1);
    }
    if (count > 64 || cells.size() + count > 16384)
      return fallback();
    for (auto x = lo[0]; x <= hi[0]; x++)
      for (auto y = lo[1]; y <= hi[1]; y++)
        for (auto z = lo[2]; z <= hi[2]; z++)
          cells.push_back({{x, y, z}, i});
  }
  // Hash to buckets then compare complete signed keys, never hash values alone.
  auto hash = [](Key3 k) {
    return (Id(k[0]) * 73856093u ^ Id(k[1]) * 19349663u ^
            Id(k[2]) * 83492791u) &
           4095;
  };
  std::array<int, 4096> head;
  head.fill(-1);
  std::vector<int> next(cells.size());
  Pairs out;
  size_t work = 0;
  for (size_t i = 0; i < cells.size(); i++) {
    auto &c = cells[i];
    size_t k = hash(c.key);
    for (int j = head[k]; j >= 0; j = next[j]) {
      if (++work > 1000000)
        return fallback();
      auto &d = cells[j];
      if (d.key != c.key || !overlap(a[c.i], a[d.i]))
        continue;
      // Emit only in the lexicographically first shared cell.
      bool first = true;
      for (unsigned t = 0; t < 3; t++)
        first &= c.key[t] ==
                 std::floor(std::max(coord(a[c.i].lo, t), coord(a[d.i].lo, t)) /
                            cell);
      if (first)
        out.emplace_back(d.i, c.i);
    }
    next[i] = head[k];
    head[k] = int(i);
  }
  std::sort(out.begin(), out.end());
  return out;
}
void validateExtra(const State &s, const Scene &v, const Config &c,
                   std::uint64_t bytes) {
  auto &o = s.options.contact;
  check(unsigned(o.broad) <= 2 && o.cell >= 1e-6 && o.cell <= 1e9 &&
        o.correction > 0 && o.correction <= 1 && o.slop >= 0 && o.slop <= .1 &&
        o.passes >= 1 && o.passes <= 8);
  check(o.enabled ||
        (o.surfaces.empty() && s.sensors.empty() && o.broad == Broad::Sweep &&
         o.passes == 1 && o.slop == 1e-7 && o.correction == .85));
  auto find = [&](Id id) -> const Body & {
    auto it = std::lower_bound(v.begin(), v.end(), id,
                               [](auto &b, Id i) { return b.sphere.id < i; });
    check(it != v.end() && it->sphere.id == id);
    return *it;
  };
  for (auto &[id, z] : o.surfaces) {
    find(id);
    check(z.layer &&
          (z.friction == -1 || (z.friction >= 0 && z.friction <= 100)) &&
          (z.restitution == -1 || (z.restitution >= 0 && z.restitution <= 1)));
  }
  check(s.sensors.size() <= 32768);
  for (auto [a, b] : s.sensors) {
    find(a);
    find(b);
    auto x = surface(s.options, a), y = surface(s.options, b);
    check(a < b && (x.trigger || y.trigger) && permit(x, y));
  }
  size_t count = 0;
  for (auto &[id, g] : s.options.shapes) {
    count += g.vertices.size();
    if (g.shape != Shape::Compound)
      check(g.parts.empty());
    if (g.shape == Shape::Compound) {
      check(o.enabled && !g.parts.empty() && g.parts.size() <= 32);
      for (auto &p : g.parts)
        check(unsigned(p.shape) <= 3 && finite(p.offset) &&
              norm(p.offset) < 1e7 && p.segment >= 0 && p.segment <= 1e7 &&
              p.radius > 0 && p.radius <= 1e7 && finite(p.half) &&
              std::min({p.half.x, p.half.y, p.half.z}) > 0 &&
              norm(p.half) <= 1e7);
    }
    if (g.shape != Shape::Mesh)
      continue;
    check(o.enabled && find(id).sphere.body.inverseMass == 0 &&
          g.vertices.size() >= 3 && g.vertices.size() <= 49152 &&
          g.vertices.size() % 3 == 0);
    for (auto x : g.vertices)
      check(finite(x) && norm(x) < 1e8);
    for (size_t i = 0; i < g.vertices.size(); i += 3) {
      auto a = g.vertices[i + 1] - g.vertices[i],
           b = g.vertices[i + 2] - g.vertices[i];
      check(norm(sdkcore::precise::area(a, b)) > 1e-13 * norm(a) * norm(b));
    }
  }
  for (auto &[_, z] : s.impulses)
    check(finite(z.localA) && finite(z.localB));
  check(count <= 196608);
  if (o.enabled)
    check(bytes + count * 96 + v.size() * 512 + o.surfaces.size() * 512 +
              (o.broad == Broad::Grid ? 1u << 20 : 0) <=
          c.budget_bytes);
}
} // namespace mtb::physics45::advanced::contact
