// Review A3 (1.1): fail the Nth allocation inside submit_after and its
// release; no ticket may stay Pending after its dependency finished, and the
// accounting identity must hold. Own binary: it replaces operator new.
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
#include <cstdlib>
#include <new>
static std::atomic<long> countdown{-1};
void *operator new(std::size_t n) {
  const long c = countdown.load();
  if (c >= 0 && countdown.fetch_sub(1) == 0) throw std::bad_alloc();
  if (void *p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
void *operator new[](std::size_t n) { return operator new(n); }
void *operator new(std::size_t n, const std::nothrow_t &) noexcept { return std::malloc(n ? n : 1); }
void *operator new[](std::size_t n, const std::nothrow_t &) noexcept { return std::malloc(n ? n : 1); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
void operator delete(void *p, const std::nothrow_t &) noexcept { std::free(p); }
void operator delete[](void *p, const std::nothrow_t &) noexcept { std::free(p); }
using namespace mtb::kernel;
int main() {
  int lost = 0, thrown = 0, completed = 0, bad_accounting = 0;
  for (long n = 0; n < 60; ++n) {
    Config c; c.enabled = true; c.workers = 2; c.protect_worker0 = false;
    Kernel k(c);
    std::atomic<bool> go{false};
    auto a = k.submit(Priority::Interactive, [&] { while (!go) std::this_thread::yield(); return 1; });
    Ticket<int> b;
    bool threw = false;
    countdown = n;
    try { b = k.submit_after({a.dependency()}, Priority::Interactive, [] { return 2; }); } catch (...) { threw = true; }
    countdown = -1;
    go = true;
    a.wait();
    if (threw) ++thrown;
    else if (auto s = b.wait_for(std::chrono::milliseconds(2000)); !s) ++lost;
    else ++completed;
    k.shutdown();
    const auto s = k.stats();
    bad_accounting += !(s.submitted == s.completed + s.failed + s.cancelled + s.deadline_missed + s.rejected && s.memory_reserved == 0);
  }
  const bool ok = lost == 0 && bad_accounting == 0 && thrown > 0;
  std::printf("kernel_deps_oom_test: %d/3 checks passed (lost %d, thrown %d, completed %d, bad accounting %d)\n",
              int(lost == 0) + int(bad_accounting == 0) + int(thrown > 0), lost, thrown, completed, bad_accounting);
  return ok ? 0 : 1;
}
