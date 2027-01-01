// Round 5 S2: an allocation failure while purging a full lane must leave the
// job accounted and its reservation released. Own binary: it replaces
// operator new (armed only around one submit on this thread).
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
#include <cstdlib>
#include <new>
static thread_local bool arm = false;
void *operator new(std::size_t n) {
  // Fails the purge's reserve(1): one Job (a shared_ptr) is 16 bytes. The
  // state and body allocations in submit() are larger or use small-buffer storage.
  if (arm && n == sizeof(std::shared_ptr<int>)) { arm = false; throw std::bad_alloc(); }
  if (void *p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
// Every other form is replaced too, so all allocations pair with free()
// (ASan flagged the nothrow form, used by stable_partition, as mismatched).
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
using namespace std::chrono_literals;
int main() {
  Config ca; ca.enabled = true; ca.workers = 1; ca.capacity[2] = 2;
  ca.memory_limit = 1000; ca.memory_in_use = [] { return std::size_t(0); };
  Config cb; cb.enabled = true; cb.workers = 1;
  Kernel a(ca), b(cb);
  std::atomic<bool> gate{false}, busy{false};
  auto blocker = a.submit(Priority::Interactive, [&] { busy = true; while (!gate) std::this_thread::sleep_for(1ms); });
  while (!busy) std::this_thread::sleep_for(1ms);
  auto t1 = a.submit(Priority::Background, [] {});
  auto t2 = a.submit(Priority::Background, [] {});
  b.submit(Priority::Interactive, [&] { t1.wait(); }).wait(); // stale entry; lane full
  Options o; o.memory_estimate = 100;
  int checks = 0, failures = 0;
  auto check = [&](bool c, const char *what) { ++checks; if (!c) { ++failures; std::printf("FAIL %s\n", what); } };
  bool threw = false;
  arm = true;
  try { auto t = a.submit(Priority::Background, [] {}, o); } catch (const std::bad_alloc &) { threw = true; }
  arm = false;
  gate = true; blocker.wait(); t2.wait();
  a.shutdown();
  auto s = a.stats();
  const unsigned long long term = s.completed + s.rejected + s.cancelled + s.deadline_missed + s.failed;
  check(threw, "the purge allocation failure was injected");
  check(term == s.submitted, "every submitted job reached a terminal state");
  check(s.memory_reserved == 0, "reservation released");
  std::printf("kernel_oom_test: %d/%d checks passed\n", checks - failures, checks);
  return failures ? 1 : 0;
}
