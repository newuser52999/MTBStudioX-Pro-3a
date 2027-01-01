#pragma once
#include "bounds_pool.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>
namespace mtbx::core {
// Only the end of each sorted X interval is offloaded. Boundary verification
// proves the range is complete, including ties, before the solver uses it.
using RangeKernel = bool (*)(const double *, const double *, unsigned *,
                             unsigned, unsigned);
struct RangePlan {
  unsigned workers = 1, wave = 0;
  RangeKernel kernel = nullptr;
  BoundsPool *pool = nullptr;
  bool adaptive_axis = false;
  unsigned accepted = 0, rejected = 0, parallel = 0;
};
inline thread_local RangePlan *range_plan = nullptr;
struct RangeScope {
  RangePlan *saved;
  explicit RangeScope(RangePlan &plan)
      : saved(std::exchange(range_plan, &plan)) {}
  ~RangeScope() { range_plan = saved; }
  RangeScope(const RangeScope &) = delete;
};
// Keep the historical X-only pair API for direct SDK users. Within an
// integrated frame choose the widest axis, retaining canonical pair order.
template <class V> inline double component(const V &v, unsigned d) {
  return d == 0 ? v.x : (d == 1 ? v.y : v.z);
}
template <class Scene> unsigned sweep_axis(const Scene &s) {
  if (!range_plan || !range_plan->adaptive_axis || s.size() < 2)
    return 0;
  double best = -1;
  unsigned axis = 0;
  for (unsigned d = 0; d < 3; ++d) {
    double lo = component(s.front().body.position, d), hi = lo;
    for (auto &b : s) {
      double x = component(b.body.position, d);
      if (!std::isfinite(x))
        throw std::invalid_argument("nonfinite sweep");
      lo = std::min(lo, x);
      hi = std::max(hi, x);
    }
    if (hi - lo > best) {
      best = hi - lo;
      axis = d;
    }
  }
  return axis;
}
template <class Bounds>
std::vector<std::pair<std::size_t, std::size_t>>
sorted_pairs(const Bounds &bounds) {
  using Index = std::size_t;
  const Index n = bounds.size();
  std::vector<std::pair<Index, Index>> pairs;
  auto *p = range_plan;
  std::vector<unsigned> end;
  if (p && n >= 2 && n <= 4096 && (p->wave || (p->workers > 1 && n >= 64))) {
    end.resize(n);
    bool ok = false;
    if (p->wave) {
      std::vector<double> lo(n), hi(n);
      for (Index i = 0; i < n; ++i) {
        lo[i] = bounds[i].lo;
        hi[i] = bounds[i].hi;
      }
      try {
        ok = p->kernel &&
             p->kernel(lo.data(), hi.data(), end.data(), unsigned(n), p->wave);
      } catch (...) {
        ok = false;
      }
      for (Index i = 0; ok && i < n; ++i) {
        auto j = end[i];
        ok = j > i && j <= n && bounds[j - 1].lo <= bounds[i].hi &&
             (j == n || bounds[j].lo > bounds[i].hi);
      }
      if (ok)
        ++p->accepted;
      else
        ++p->rejected;
    }
    if (!ok && p->workers > 1 && n >= 64) {
      const Index workers = std::min<Index>(8, p->workers);
      auto work = [&](Index w) {
        for (Index i = w; i < n; i += workers) {
          const auto it = std::upper_bound(
              bounds.begin() + i + 1, bounds.end(), bounds[i].hi,
              [](double x, const auto &y) { return x < y.lo; });
          end[i] = unsigned(it - bounds.begin());
        }
      };
      std::vector<std::future<void>> jobs;
      jobs.reserve(workers);
      if (p->pool) {
        try {
          for (Index w = 1; w < workers; ++w)
            jobs.push_back(p->pool->submit([&, w] { work(w); }));
          work(0);
          ok = true;
        } catch (...) {
          ok = false;
        }
        for (auto &job : jobs)
          try {
            job.get();
          } catch (...) {
            ok = false;
          }
      }
      if (ok)
        ++p->parallel;
    }
    if (!ok)
      end.clear();
  }
  if (!end.empty()) {
    Index count = 0;
    for (Index i = 0; i < n; ++i)
      count += end[i] - i - 1;
    pairs.reserve(count);
  }
  for (Index i = 0; i < n; ++i)
    for (Index j = i + 1;
         j < (end.empty() ? n : end[i]) && bounds[j].lo <= bounds[i].hi; ++j)
      pairs.emplace_back(std::min(bounds[i].i, bounds[j].i),
                         std::max(bounds[i].i, bounds[j].i));
  std::sort(pairs.begin(), pairs.end());
  return pairs;
}
} // namespace mtbx::core
