// Adversarial reproducer from the independent review of 8bd89a0 (kept as a regression probe; run by run_checks.sh).
// job_kernel_has_free_worker counts a protected worker 0 (cannot dequeue Background) and
// workers blocked in wait_for as free: a limited waiter blocks forever instead of refusing.
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
using namespace mtb::kernel; using namespace std::chrono_literals;
int main() {
  Config c; c.enabled = true; c.workers = 3; c.protect_worker0 = true;
  Kernel k(c);
  auto j = std::make_shared<Ticket<int>>();
  std::atomic<bool> ready{false};
  // W1: waits with wait_for (documented: never helps) on j
  auto a = k.submit(Priority::Interactive, [&, j] { while (!ready) std::this_thread::yield(); auto s = j->wait_for(std::chrono::hours(1)); return s ? int(*s) : -1; });
  // W2: at help limit, waits on j
  auto b = k.submit(Priority::Interactive, [&, j] { while (!ready) std::this_thread::yield(); std::this_thread::sleep_for(20ms);
    detail::help_depth = detail::max_help_depth; auto s = j->wait(); detail::help_depth = 0; return int(s); });
  std::this_thread::sleep_for(50ms);
  *j = k.submit(Priority::Background, [] { return 5; }); // only W0 idle, and W0 takes FrameCritical only
  ready = true;
  auto s = b.wait_for(3s);
  std::printf("r5: limited waiter -> %s\n", s ? to_string(Status(b.get())) : "HANG (false 'free worker': protected W0 / wait_for counted as free)");
  std::fflush(stdout); std::_Exit(s ? 0 : 124);
}
