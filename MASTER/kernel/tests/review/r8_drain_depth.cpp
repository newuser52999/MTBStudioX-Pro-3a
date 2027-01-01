// Adversarial reproducer from the independent review of 8bd89a0 (kept as a regression probe; run by run_checks.sh).
// Disabled kernel: job released in a trampoline that spawns submit_after + get, nested N deep (drain in drain).
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
using namespace mtb::kernel; using namespace std::chrono_literals;
Kernel *K; Dependency root;
int step(int n) {
  if (n == 0) return 0;
  auto t = K->submit_after({root}, Priority::Interactive, [n] { return step(n - 1) + 1; });
  return t.get();
}
int main(int argc, char **argv) {
  int n = atoi(argv[1]);
  Kernel k; K = &k; Config c; c.enabled = true; c.workers = 1; Kernel ke(c);
  auto a = ke.submit(Priority::Interactive, [] { std::this_thread::sleep_for(10ms); return 1; });
  root = a.dependency();
  auto b = k.submit_after({root}, Priority::Interactive, [n] { return step(n); }); // released inside trampoline
  auto s = b.wait_for(60s);
  std::printf("r8 n=%d -> %s %d\n", n, s ? to_string(*s) : "timeout", s && *s == Status::Ok ? b.get() : -1);
  // Also flat 100k chain, each job waiting on its predecessor inside the trampoline
  auto c0 = ke.submit(Priority::Interactive, [] { std::this_thread::sleep_for(10ms); return 0; });
  auto outer = k.submit_after({c0.dependency()}, Priority::Interactive, [&] {
    std::vector<Ticket<int>> v; v.reserve(100000);
    v.push_back(k.submit_after({c0.dependency()}, Priority::Interactive, [] { return 0; }));
    for (int i = 1; i < 100000; ++i) { auto p = v.back(); v.push_back(k.submit_after({p.dependency()}, Priority::Interactive, [p] { return p.get() + 1; })); }
    return v.back().get();
  });
  auto s2 = outer.wait_for(60s);
  std::printf("r8 flat 100k chain in trampoline -> %s %d\n", s2 ? to_string(*s2) : "timeout", s2 && *s2 == Status::Ok ? outer.get() : -1);
}
