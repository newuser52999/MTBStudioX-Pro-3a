// Adversarial reproducer from the independent review of 8bd89a0 (kept as a regression probe; run by run_checks.sh).
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
#include <cstdlib>
#include <new>
static std::atomic<long> countdown{-1};
void *operator new(std::size_t n) { long c = countdown.load(); if (c >= 0 && countdown.fetch_sub(1) == 0) throw std::bad_alloc(); if (void *p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
using namespace mtb::kernel; using namespace std::chrono_literals;
int main() {
  int lost = 0, bad = 0, thrown = 0, runs = 0;
  for (int variant = 0; variant < 4; ++variant)
  for (long n = 0; n < 150; ++n) {
    Config c; c.enabled = variant != 1; c.workers = 2; c.protect_worker0 = false;
    Kernel k(c); Config e; e.enabled = true; e.workers = 1; Kernel ke(e);
    std::atomic<bool> go{false};
    auto a = ke.submit(Priority::Interactive, [&]() -> int { while (!go) std::this_thread::yield(); if (variant == 2) throw std::runtime_error("f"); return 1; });
    auto a2 = k.submit(Priority::Interactive, [] { return 3; });
    Ticket<int> b, d;
    countdown = n;
    try { b = k.submit_after({a.dependency(), a2.dependency()}, Priority::Interactive, [] { return 2; });
          d = k.submit_after({b.dependency()}, Priority::Background, [] { return 4; }); } catch (...) { ++thrown; }
    if (variant == 3) { countdown = -1; k.shutdown(); countdown = n; }
    go = true;
    a.wait_for(5s);
    std::this_thread::sleep_for(1ms);
    countdown = -1;
    for (auto *t : {&b, &d}) if (t->valid()) { auto s = t->wait_for(3s); if (!s) { ++lost; std::printf("lost v=%d n=%ld %s\n", variant, n, t==&b?"b":"d"); } ++runs; }
    k.shutdown();
    auto s = k.stats();
    { bool bb = !(s.submitted == s.completed + s.failed + s.cancelled + s.deadline_missed + s.rejected && s.memory_reserved == 0); if (bb) std::printf("bad v=%d n=%ld sub=%llu done=%llu\n", variant, n, (unsigned long long)s.submitted, (unsigned long long)(s.completed + s.failed + s.cancelled + s.deadline_missed + s.rejected)); bad += bb; }
  }
  std::printf("r9 OOM sweep: tickets=%d lost=%d bad_accounting=%d thrown=%d\n", runs, lost, bad, thrown);
  return lost || bad;
}
