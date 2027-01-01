// Adversarial reproducer from the independent review of 8bd89a0 (kept as a regression probe; run by run_checks.sh).
// At help limit with another genuinely free (busy-then-free) worker: must block, not refuse.
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
using namespace mtb::kernel; using namespace std::chrono_literals;
int main() {
  Config c; c.enabled = true; c.workers = 2; c.protect_worker0 = false;
  Kernel k(c);
  std::atomic<bool> bstarted{false};
  auto busy = k.submit(Priority::Interactive, [&] { bstarted = true; std::this_thread::sleep_for(100ms); return 0; });
  while (!bstarted) std::this_thread::yield();
  auto w = k.submit(Priority::Interactive, [&] {
    auto j = k.submit(Priority::Interactive, [] { return 7; }); // inline?  current_kernel==k -> inline! use other kernel below
    (void)j; return 0; });
  w.wait();
  // Waiter is a worker of kernel A at the help limit waiting on a job queued on B (2 workers, one busy 100ms).
  Config ca = c; ca.workers = 1; Kernel a(ca);
  Kernel b(c);
  std::atomic<bool> b1{false}, b2{false};
  auto x1 = b.submit(Priority::Interactive, [&] { b1 = true; std::this_thread::sleep_for(300ms); return 0; });
  auto x2 = b.submit(Priority::Interactive, [&] { b2 = true; std::this_thread::sleep_for(100ms); return 0; });
  while (!b1 || !b2) std::this_thread::yield();
  auto r = a.submit(Priority::Interactive, [&] {
    auto j = b.submit(Priority::Interactive, [] { return 7; }); // queued; b worker free after 100ms
    detail::help_depth = detail::max_help_depth; // simulate reaching the help limit (as after 512 nested helps)
    auto st = j.wait();
    detail::help_depth = 0;
    return int(st);
  });
  std::printf("r2a cross-kernel (b: 2 workers busy 300/100ms, a-worker limited): %s\n", to_string(Status(r.get())));
  // Same-kernel: kernel with 2 workers, waiter is one of them, other busy 100ms.
  Kernel k2(c);
  std::atomic<bool> s2{false};
  auto y = k2.submit(Priority::Interactive, [&] { s2 = true; std::this_thread::sleep_for(100ms); return 0; });
  while (!s2) std::this_thread::yield();
  Kernel k3(ca);
  // a k2 worker waiting on a k2 job: submit from k3 worker so it queues on k2, then wait from a k2 worker.
  std::shared_ptr<Ticket<int>> jj = std::make_shared<Ticket<int>>();
  std::atomic<bool> ready{false};
  auto waiter = k2.submit(Priority::Interactive, [&, jj] {
    while (!ready) std::this_thread::yield();
    detail::help_depth = detail::max_help_depth;
    auto st = jj->wait(); detail::help_depth = 0; return int(st); });
  // y occupies one k2 worker, waiter the other. Queue j on k2 from main; busy worker frees at 100 ms.
  *jj = k2.submit(Priority::Interactive, [] { return 7; });
  ready = true;
  std::printf("r2b same-kernel (other worker free after ~100ms): %s  waits_refused=%llu\n", to_string(Status(waiter.get())),
              (unsigned long long)k2.stats().waits_refused);
}
