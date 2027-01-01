#pragma once
// HM AML V10 runtime integration for the adaptive kernel.
// Calls the unchanged mtb::math10 entry points; the kernel only decides where
// and when they run. mtb::math10::submit_grid() is left untouched as the
// fallback single-slot path.
#include "mtb/kernel/adaptive_kernel.hpp"
#include "mtb/kernel/bounded_cache.hpp"
#include "runtime.hpp"
#include <cstring>

namespace mtb::kernel {

struct GridKey {
  unsigned nx, ny, nz;
  int method;
  std::vector<double> rhs; // full copy: equality is exact, no hash-collision risk
  bool operator==(const GridKey &o) const {
    return nx == o.nx && ny == o.ny && nz == o.nz && method == o.method && rhs.size() == o.rhs.size() &&
           (rhs.empty() || std::memcmp(rhs.data(), o.rhs.data(), rhs.size() * sizeof(double)) == 0);
  }
};
struct GridKeyHash {
  std::size_t operator()(const GridKey &k) const noexcept {
    std::uint64_t h = 1469598103934665603ull ^ (std::uint64_t(k.nx) << 40 ^ std::uint64_t(k.ny) << 20 ^ k.nz ^ std::uint64_t(k.method) << 60);
    for (double d : k.rhs) { std::uint64_t b; std::memcpy(&b, &d, 8); h = (h ^ b) * 1099511628211ull; }
    return std::size_t(h);
  }
};

class AmlService {
public:
  // cache_bytes = 0 disables caching of grid results.
  // Queued jobs hold the cache through a shared_ptr, so destroying the service
  // before its jobs run is safe.
  AmlService(Kernel &k, std::size_t cache_bytes = 0)
      : k_(k), cache_(std::make_shared<Cache>(cache_bytes, [](const GridKey &key, const math10::GridResult &r) {
          return sizeof(GridKey) + key.rhs.size() * 8 + r.values.size() * 8 + r.method.size() + r.error.size() + 64;
        })), caching_(cache_bytes > 0) {}

  Ticket<math10::Result> module(unsigned id, math10::Values args, Priority p = Priority::Interactive, Options o = {}) {
    return k_.submit(p, [id, a = std::move(args)] { return math10::run(id, a); }, o);
  }

  Ticket<math10::GridResult> grid(unsigned nx, unsigned ny, unsigned nz, math10::Values rhs,
                                  math10::GridMethod m = math10::GridMethod::MatrixFree,
                                  Priority p = Priority::Background, Options o = {}) {
    if (o.memory_estimate == 0) o.memory_estimate = rhs.size() * sizeof(double) * 12; // CSR + Krylov vectors
    std::shared_ptr<Cache> cache = caching_ ? cache_ : nullptr;
    return k_.submit(p, [cache, nx, ny, nz, m, b = std::move(rhs)]() mutable {
      if (!cache) return math10::grid(nx, ny, nz, b, m);
      GridKey key{nx, ny, nz, int(m), std::move(b)};
      if (auto hit = cache->get(key)) return *hit;
      auto r = math10::grid(nx, ny, nz, key.rhs, m);
      if (r.ok) cache->put(key, r);
      return r;
    }, o);
  }

  void invalidate() { cache_->invalidate_all(); }
  CacheStats cache_stats() const { return cache_->stats(); }

private:
  using Cache = BoundedCache<GridKey, math10::GridResult, GridKeyHash>;
  Kernel &k_;
  std::shared_ptr<Cache> cache_;
  bool caching_;
};

} // namespace mtb::kernel
