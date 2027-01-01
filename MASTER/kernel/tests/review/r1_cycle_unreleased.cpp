// Adversarial reproducer from the independent review of 8bd89a0 (kept as a regression probe; run by run_checks.sh).
// Wait cycle through an unreleased submit_after job: must refuse (header (b)), not deadlock.
// O (worker 1) waits on J = submit_after({D}); D (worker 2) waits on O.
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
using namespace mtb::kernel; using namespace std::chrono_literals;
int main() {
  Config c; c.enabled = true; c.workers = 2; c.protect_worker0 = false;
  Kernel k(c);
  auto O = std::make_shared<Ticket<int>>();
  auto D = std::make_shared<Ticket<int>>();
  std::atomic<bool> dset{false};
  *O = k.submit(Priority::Interactive, [&, D]() -> int {
    while (!dset) std::this_thread::yield();
    std::this_thread::sleep_for(50ms); // D is running on the other worker, blocked on O
    auto J = k.submit_after({D->dependency()}, Priority::Interactive, [] { return 1; });
    return int(J.wait());
  });
  std::this_thread::sleep_for(20ms);
  *D = k.submit(Priority::Interactive, [O] { return int(O->wait()); });
  dset = true;
  auto s = O->wait_for(5s);
  std::printf("r1: O=%s\n", s ? to_string(Status(O->get())) : "HANG (cycle via unreleased dependant not detected)");
  std::fflush(stdout); std::_Exit(s ? 0 : 124);
}
