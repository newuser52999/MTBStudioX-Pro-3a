// Dependency-chain probe: run in its own process under a watchdog.
//   dep_chain_probe N MODE [WORKERS] [STACK_BYTES_PER_JOB]
// MODE sync  : job i calls t[i+1].wait() (synchronous waits). Both workers are
//              occupied before the chain is released, so only one can help.
// MODE after : job i+1 is submitted with submit_after(t[i]) (explicit
//              dependencies, no waiting worker). Only in builds that have it.
// Output: N,mode,workers,completed,refused,failed,max_nesting,ms
// Exit: 0 all completed, 3 chain ended with a recoverable error, 4 wrong result.
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace mtb::kernel;

static std::atomic<int> max_nest{0};
static void note_nesting() {
#ifdef MTB_KERNEL_HAS_NESTING_PROBE
  int d = detail::help_depth, cur = max_nest.load();
  while (d > cur && !max_nest.compare_exchange_weak(cur, d)) {}
#endif
}
// Stack held by the job's own frame across its nested wait (a helper that
// returned first would free it; an earlier version of this probe did that).
#define BURN_STACK(bytes) volatile char *burn_ = static_cast<volatile char *>(__builtin_alloca((bytes) + 1)); \
  for (std::size_t bi_ = 0; bi_ < (bytes); bi_ += 512) burn_[bi_] = char(bi_)

int main(int argc, char **argv) {
  const int n = argc > 1 ? std::atoi(argv[1]) : 513;
  const std::string mode = argc > 2 ? argv[2] : "sync";
  const unsigned workers = argc > 3 ? unsigned(std::atoi(argv[3])) : 2;
  const std::size_t stack = argc > 4 ? std::size_t(std::atoll(argv[4])) : 0;
  Config c; c.enabled = true; c.workers = workers; c.protect_worker0 = false;
  c.capacity[1] = std::size_t(n) + 16;
  Kernel k(c);
  std::vector<Ticket<int>> t(static_cast<std::size_t>(n));
  std::atomic<int> started{0}, completed{0};
  std::atomic<bool> go{false};
  const auto t0 = Clock::now();
  if (mode == "sync") {
    for (int i = 0; i < n; ++i)
      t[std::size_t(i)] = k.submit(Priority::Interactive, [&, i]() -> int {
        ++started;
        while (!go) std::this_thread::yield();
        note_nesting();
        BURN_STACK(stack);
        int v = 1;
        if (i + 1 < n) v = t[std::size_t(i) + 1].get() + 1 + int(burn_[0] & 0); // throws if the wait is refused or the dependency failed
        ++completed;
        return v;
      });
    while (started.load() < int(std::min<unsigned>(workers, unsigned(n)))) std::this_thread::yield();
    go = true;
  } else if (mode == "after") {
#ifdef MTB_KERNEL_HAS_SUBMIT_AFTER
    // Chain in reverse dependency order: job i runs after job i-1, value = i+1.
    go = true;
    t[0] = k.submit(Priority::Interactive, [&] { BURN_STACK(stack); ++completed; return 1 + int(burn_[0] & 0); });
    for (int i = 1; i < n; ++i) {
      auto prev = t[std::size_t(i) - 1];
      t[std::size_t(i)] = k.submit_after({prev.dependency()}, Priority::Interactive,
                                         [&, prev]() mutable { note_nesting(); BURN_STACK(stack); ++completed; return prev.get() + 1 + int(burn_[0] & 0); });
    }
#else
    std::printf("%d,after,%u,unsupported\n", n, workers);
    return 5;
#endif
  }
  Ticket<int> &last = mode == "sync" ? t[0] : t[std::size_t(n) - 1];
  const Status s = last.wait();
  const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
  int refused = 0, failed = 0;
  for (auto &x : t) { const Status xs = x.wait(); failed += xs == Status::Failed; if (xs == Status::Failed && x.error().find("refused") != std::string::npos) ++refused; }
  std::printf("%d,%s,%u,%d,%d,%d,%d,%.1f\n", n, mode.c_str(), workers, completed.load(), refused, failed, max_nest.load(), ms);
  if (s == Status::Ok) return last.get() == n ? 0 : 4;
  return 3;
}
