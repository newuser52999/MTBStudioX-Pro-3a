// Adversarial reproducer from the independent review of 8bd89a0 (kept as a regression probe; run by run_checks.sh).
// H1 incomplete: disabled kernel job released from a trampoline callback registers submit_after, then wait_for/status.
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
using namespace mtb::kernel; using namespace std::chrono_literals;
int main() {
  Kernel k; Config c; c.enabled = true; c.workers = 1; Kernel ke(c);
  auto a = ke.submit(Priority::Interactive, [] { std::this_thread::sleep_for(20ms); return 1; });
  auto b = k.submit_after({a.dependency()}, Priority::Interactive, [&] {
    auto cc = k.submit_after({a.dependency()}, Priority::Interactive, [] { return 41; });
    auto s = cc.wait_for(500ms);
    return s ? int(*s) : -1;
  });
  int v = b.get();
  std::printf("r3 wait_for: %d (%s)\n", v, v == -1 ? "TIMED OUT: deferred release never ran" : "ok");
  auto a2 = ke.submit(Priority::Interactive, [] { std::this_thread::sleep_for(20ms); return 1; });
  auto d = k.submit_after({a2.dependency()}, Priority::Interactive, [&] {
    auto cc = k.submit_after({a2.dependency()}, Priority::Interactive, [] { return 41; });
    for (int i = 0; i < 200 && cc.status() == Status::Pending; ++i) std::this_thread::sleep_for(1ms);
    return int(cc.status());
  });
  std::printf("r3 status() poll 200ms: %s\n", to_string(Status(d.get())));
}
