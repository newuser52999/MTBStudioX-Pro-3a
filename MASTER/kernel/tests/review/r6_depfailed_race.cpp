// Adversarial reproducer from the independent review of 8bd89a0 (kept as a regression probe; run by run_checks.sh).
// dependency_failed is bumped after the dependant is signalled: wait() can return before the stat is visible.
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
using namespace mtb::kernel;
int main() {
  Config c; c.enabled = true; c.workers = 2; c.protect_worker0 = false; Kernel k(c);
  int stale = 0, N = 20000;
  for (int i = 0; i < N; ++i) {
    auto before = k.stats().dependency_failed;
    auto a = k.submit(Priority::Interactive, []() -> int { throw std::runtime_error("x"); });
    auto b = k.submit_after({a.dependency()}, Priority::Interactive, [] { return 1; });
    b.wait();
    if (k.stats().dependency_failed != before + 1) ++stale;
    while (k.stats().dependency_failed != before + 1) std::this_thread::yield();
  }
  std::printf("r6: stats stale after wait() in %d/%d iterations\n", stale, N);
  return stale ? 1 : 0;
}
