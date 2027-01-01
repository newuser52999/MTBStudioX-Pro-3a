// Adversarial reproducer from the independent review of 8bd89a0 (kept as a regression probe; run by run_checks.sh).
// Release (queued under lock) vs helper claim: exactly once, never before deps, no lost jobs.
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
using namespace mtb::kernel; using namespace std::chrono_literals;
int main(int argc, char **argv) {
  int N = argc > 1 ? atoi(argv[1]) : 3000;
  Config c1; c1.enabled = true; c1.workers = 1;
  Config c2; c2.enabled = true; c2.workers = 2; c2.protect_worker0 = false;
  Kernel A(c1), B(c2), D; // D disabled
  int early = 0, twice = 0, lost = 0;
  for (int i = 0; i < N; ++i) {
    std::atomic<bool> dep_done{false}; std::atomic<int> ran{0};
    Kernel &target = (i % 3 == 0) ? D : B;
    auto a = A.submit(Priority::Interactive, [&] { dep_done = true; return 1; });
    auto j = target.submit_after({a.dependency()}, Priority::Interactive, [&] { if (!dep_done) return -1; ++ran; return 2; });
    // waiter: a worker of B (helps) and the main thread (non-worker)
    auto w = B.submit(Priority::Interactive, [j] { return int(j.wait()); });
    auto s1 = j.wait_for(5s); auto s2 = w.wait_for(5s);
    if (!s1 || !s2) { ++lost; continue; }
    if (j.get() == -1) ++early;
    if (ran != 1) ++twice;
  }
  std::printf("r7 N=%d early=%d ran!=1:%d lost=%d  B.refused=%llu\n", N, early, twice, lost, (unsigned long long)B.stats().waits_refused);
  return early || twice || lost;
}
