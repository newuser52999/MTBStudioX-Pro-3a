// One check per defect found by the independent review (D1-D11) and fixed.
// Run normally, under TSan and under ASan/UBSan. Exit 0 only if all pass.
#include "mtb/kernel/aml_kernel.hpp"
#include <cstdio>
#include <cstring>

extern "C" {
int mtb_hm_run(unsigned, const double *, size_t, double *, size_t, size_t *);
const char *mtb_hm_last_error(void);
}

using namespace mtb::kernel;
using namespace std::chrono_literals;
static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static Config on(unsigned n) { Config c; c.enabled = true; c.workers = n; return c; }

// D1: stats() while jobs are queued must not race (TSan). Second review: the
// first version of this check did not catch the old race; this one does
// (queue_high_water is written on every enqueue while stats() polls it).
static void d1_stats_race() {
  Kernel k(on(2));
  std::atomic<bool> stop{false};
  std::atomic<unsigned long> seen{0};
  std::thread poll([&] { while (!stop) seen += k.stats().queue_high_water[1]; });
  for (int r = 0; r < 50; ++r) {
    std::vector<Ticket<int>> t;
    for (int i = 0; i < 200; ++i) t.push_back(k.submit(Priority::Interactive, [i] { return i; }, {Clock::time_point::max(), {}, Overflow::RunInline, 0}));
    for (auto &x : t) x.wait();
  }
  stop = true; poll.join();
  CHECK(k.stats().completed == 10000);
}

// D2: a throwing combine must not leave chunk jobs using a dead chunk functor.
static void d2_reduce_unwind() {
  Kernel k(on(2));
  std::atomic<int> ran{0};
  bool threw = false;
  try {
    std::vector<double> owned(1000, 1.0);
    k.deterministic_reduce(owned.size(), 10, 0.0,
        [owned, &ran](size_t b, size_t e) { std::this_thread::sleep_for(1ms); ++ran; double s = 0; for (size_t i = b; i < e; ++i) s += owned[i]; return s; },
        [](double, double) -> double { throw std::runtime_error("combine"); });
  } catch (const std::runtime_error &) { threw = true; }
  CHECK(threw);
  CHECK(ran.load() == 100); // every chunk finished before the exception left
}

// D3: chunk count must not overflow.
static void d3_grain_overflow() {
  Kernel k(on(2));
  std::atomic<int> calls{0};
  auto [s1, r1] = k.deterministic_reduce(10, SIZE_MAX, size_t(0), [&](size_t b, size_t e) { ++calls; return e - b; }, std::plus<size_t>());
  CHECK(s1 == Status::Ok && r1 == 10 && calls == 1);
  auto [s2, r2] = k.deterministic_reduce(SIZE_MAX, SIZE_MAX / 2 + 1, size_t(0), [](size_t b, size_t e) { return e - b; }, std::plus<size_t>());
  CHECK(s2 == Status::Ok && r2 == SIZE_MAX);
  // Correction check (review t3): an impossible chunk count is Rejected, not a crash.
  auto [s3, r3] = k.deterministic_reduce(SIZE_MAX, 2, size_t(7), [](size_t, size_t) { return size_t(1); }, std::plus<size_t>());
  CHECK(s3 == Status::Rejected && r3 == 0);
}

// D4: admission saturates and counts admitted-but-unfinished estimates.
static void d4_admission() {
  Config c = on(2); c.memory_limit = 1000; c.memory_in_use = [] { return std::size_t(0); };
  Kernel k(c);
  Options huge; huge.memory_estimate = SIZE_MAX - 50;
  CHECK(k.submit(Priority::Background, [] { return 0; }, huge).wait() == Status::Rejected);
  std::atomic<bool> release{false};
  Options o; o.memory_estimate = 800;
  std::vector<Ticket<int>> t;
  int admitted = 0;
  for (int i = 0; i < 10; ++i) {
    t.push_back(k.submit(Priority::Background, [&] { while (!release) std::this_thread::sleep_for(1ms); return 0; }, o));
    admitted += t.back().status() != Status::Rejected;
  }
  CHECK(admitted == 1);
  release = true;
  for (auto &x : t) x.wait();
  CHECK(k.stats().memory_reserved == 0);
}

// D5: shutdown() from a worker resolves every queued ticket; concurrent
// shutdown callers both return.
static void d5_shutdown_from_worker() {
  Kernel k(on(1));
  auto queued = std::make_shared<Ticket<int>>();
  auto first = k.submit(Priority::Interactive, [&] {
    std::this_thread::sleep_for(20ms);
    k.shutdown();
    return 1;
  });
  *queued = k.submit(Priority::Interactive, [] { return 2; });
  auto s = queued->wait_for(2s);
  CHECK(s && *s == Status::Cancelled);
  CHECK(first.wait() == Status::Ok);
  Kernel k2(on(2));
  std::thread a([&] { k2.shutdown(); }), b([&] { k2.shutdown(); });
  a.join(); b.join();
  CHECK(!k2.enabled());
}

// D6: with two workers, Interactive + Background load must not block frame work.
static void d6_frame_protected() {
  Kernel k(on(2));
  std::atomic<bool> release{false};
  auto spin = [&] { while (!release) std::this_thread::sleep_for(1ms); return 0; };
  auto bg = k.submit(Priority::Background, spin);
  std::this_thread::sleep_for(50ms);
  auto ia = k.submit(Priority::Interactive, spin);
  std::this_thread::sleep_for(50ms);
  auto f = k.submit(Priority::FrameCritical, [] { return 1; });
  auto s = f.wait_for(300ms);
  CHECK(s && *s == Status::Ok);
  release = true; bg.wait(); ia.wait();
}

// D7: counters are updated before the ticket is signalled.
static void d7_stats_after_wait() {
  Kernel k(on(2));
  int stale = 0;
  for (int i = 0; i < 2000; ++i) {
    auto t = k.submit(Priority::Interactive, [] { return 0; });
    t.wait();
    stale += k.stats().completed != std::uint64_t(i + 1);
  }
  CHECK(stale == 0);
}

// D8: nested inline only for the same kernel.
static void d8_cross_kernel() {
  Kernel a(on(1));
  Config c = on(1); c.memory_limit = 10; c.memory_in_use = [] { return std::size_t(100); };
  Kernel b(c);
  Options o; o.memory_estimate = 1;
  auto t = a.submit(Priority::Interactive, [&] { return int(b.submit(Priority::Background, [] { return 0; }, o).wait()); });
  CHECK(Status(t.get()) == Status::Rejected);
}

// D10: destroying AmlService before its queued job runs is safe (ASan).
static void d10_service_lifetime() {
  Kernel k(on(1));
  std::atomic<bool> release{false};
  auto block = k.submit(Priority::Background, [&] { while (!release) std::this_thread::sleep_for(1ms); });
  Ticket<mtb::math10::GridResult> g;
  {
    auto svc = std::make_unique<AmlService>(k, 1 << 20);
    g = svc->grid(8, 8, 8, std::vector<double>(512, 1.0));
  }
  release = true;
  CHECK(g.wait() == Status::Ok && g.get().ok);
  block.wait();
}

// D11: ticket edge cases and C ABI error state.
static void d11_misc() {
  Kernel k(on(1));
  std::atomic<bool> release{false};
  auto t = k.submit(Priority::Interactive, [&] { while (!release) std::this_thread::sleep_for(1ms); return std::string("v"); });
  std::thread r([&] { std::this_thread::sleep_for(30ms); release = true; });
  auto s = t.wait_for(std::chrono::nanoseconds::max()); // must wait, not return nullopt
  r.join();
  CHECK(s && *s == Status::Ok);
  CHECK(t.take() == "v");
  bool threw = false;
  try { (void)t.take(); } catch (const std::logic_error &) { threw = true; }
  CHECK(threw);
  threw = false;
  try { Ticket<int>{}.wait(); } catch (const std::logic_error &) { threw = true; }
  CHECK(threw);
  double out[2]; size_t n = 0; const double x = 0.5;
  CHECK(mtb_hm_run(99, &x, 1, out, 2, &n) == 0 && std::strlen(mtb_hm_last_error()) > 0);
  CHECK(mtb_hm_run(9, &x, 1, out, 2, &n) == 1 && std::strlen(mtb_hm_last_error()) == 0);
  CHECK(mtb_hm_run(9, &x, 1, out, 1, &n) == -1 && n == 2);
  CHECK(mtb_hm_run(99, &x, 1, out, 2, &n) == 0);
  CHECK(mtb_hm_run(9, nullptr, 1, out, 2, &n) == -2 && std::strcmp(mtb_hm_last_error(), "invalid pointer") == 0); // N5
}

// N1: a worker-initiated shutdown must not join a peer that waits on it.
static void n1_worker_shutdown_no_deadlock() {
  Kernel k(on(2));
  auto fc = std::make_shared<Ticket<int>>();
  std::atomic<bool> have{false};
  auto ia = k.submit(Priority::Interactive, [&] { while (!have) std::this_thread::sleep_for(1ms); return fc->wait() == Status::Ok ? 1 : 0; });
  std::this_thread::sleep_for(20ms);
  *fc = k.submit(Priority::FrameCritical, [&] { std::this_thread::sleep_for(10ms); k.shutdown(); return 7; });
  have = true;
  auto s = fc->wait_for(3s);
  CHECK(s && *s == Status::Ok);
  auto s2 = ia.wait_for(3s);
  CHECK(s2 && *s2 == Status::Ok && ia.get() == 1);
  CHECK(!k.enabled()); // N4: shutdown from a worker disables the kernel at once
}

// N2: A -> B -> A nesting across kernels must complete.
static void n2_cross_kernel_nesting() {
  Kernel a(on(1)), b(on(1));
  auto t = a.submit(Priority::Interactive, [&] {
    return int(b.submit(Priority::Interactive, [&] { return int(a.submit(Priority::Interactive, [] { return 0; }).wait()); }).wait());
  });
  auto s = t.wait_for(3s);
  CHECK(s && *s == Status::Ok && Status(t.get()) == Status::Ok);
}

// N3: with two workers, a job waiting on a later-submitted job must complete.
static void n3_dependency_two_workers() {
  Kernel k(on(2));
  auto A = std::make_shared<Ticket<int>>();
  std::atomic<bool> have{false};
  auto B = k.submit(Priority::Interactive, [&] { while (!have) std::this_thread::sleep_for(1ms); return A->get() + 1; });
  std::this_thread::sleep_for(20ms);
  *A = k.submit(Priority::Interactive, [] { return 41; });
  have = true;
  auto s = B.wait_for(3s);
  CHECK(s && *s == Status::Ok && B.get() == 42);
}

// N6: the chunk cap bounds job records.
static void n6_chunk_cap() {
  Kernel k(on(2));
  CHECK(Kernel::max_reduce_chunks <= (std::size_t(1) << 16));
  auto [st, r] = k.deterministic_reduce(Kernel::max_reduce_chunks + 1, 1, size_t(0), [](size_t, size_t) { return size_t(1); }, std::plus<size_t>());
  CHECK(st == Status::Rejected && r == 0);
}

// Third review R1: a job helped on another kernel's worker must not touch its
// destroyed kernel (ASan/TSan).
static void r1_helped_job_outlives_kernel() {
  Kernel a(on(1));
  auto b = std::make_unique<Kernel>(on(1));
  std::atomic<bool> block{true}, started{false};
  auto busy = b->submit(Priority::Interactive, [&] { while (block) std::this_thread::sleep_for(1ms); });
  auto tb = b->submit(Priority::Interactive, [&] { started = true; std::this_thread::sleep_for(100ms); return 7; });
  auto ta = a.submit(Priority::Interactive, [tb] { return tb.wait() == Status::Ok ? tb.get() : 0; });
  while (!started) std::this_thread::sleep_for(1ms);
  block = false;
  b.reset(); // tb is still running on a's worker
  CHECK(ta.get() == 7);
}

// R2 / round 4: a dependency chain shorter than max_help_depth completes,
// and nesting never exceeds max_help_depth (the earlier 4096 cap overflowed
// the stack with 2 KB jobs).
static void r2_deep_chain() {
  const int n = 500; // < max_help_depth: 900 blocked when both workers started early (one helper)
  Config c = on(2); c.protect_worker0 = false; c.capacity[1] = n + 10;
  Kernel k(c);
  std::vector<Ticket<int>> t(n);
  std::atomic<bool> go{false};
  std::atomic<int> deepest{0};
  for (int i = 0; i < n; ++i)
    t[i] = k.submit(Priority::Interactive, [&, i] {
      while (!go) std::this_thread::yield();
      int d = detail::help_depth, cur = deepest.load();
      while (d > cur && !deepest.compare_exchange_weak(cur, d)) {}
      return i + 1 < n ? int(t[i + 1].wait() == Status::Ok) : 1;
    });
  go = true;
  auto s = t[0].wait_for(30s);
  CHECK(s && *s == Status::Ok);
  CHECK(deepest.load() <= 512 && detail::max_help_depth <= 512);
}

// R3: wait_for on a worker honours its timeout (it does not help).
static void r3_wait_for_timeout_on_worker() {
  Kernel k(on(1));
  auto outer = k.submit(Priority::Interactive, [&] {
    auto slow = std::make_shared<Ticket<int>>();
    Kernel other(on(1));
    std::atomic<bool> hold{true};
    auto busy = other.submit(Priority::Interactive, [&] { while (hold) std::this_thread::sleep_for(1ms); return 0; });
    *slow = other.submit(Priority::Interactive, [] { std::this_thread::sleep_for(300ms); return 1; });
    const auto t0 = Clock::now();
    auto r = slow->wait_for(5ms);
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    hold = false;
    slow->wait();
    return !r && ms < 100 ? 1 : 0;
  });
  CHECK(outer.get() == 1);
}

// R4: two kernels shutting each other down from their workers complete.
static void r4_cross_shutdown() {
  auto a = std::make_unique<Kernel>(on(1)), b = std::make_unique<Kernel>(on(1));
  auto ta = a->submit(Priority::Interactive, [&] { b->shutdown(); });
  auto tb = b->submit(Priority::Interactive, [&] { a->shutdown(); });
  auto sa = ta.wait_for(3s), sb = tb.wait_for(3s);
  CHECK(sa && sb);
  a.reset(); b.reset();
}

// R5: jobs already run by a helper do not count against queue capacity.
static void r5_no_stale_capacity() {
  Config c = on(1); c.capacity[2] = 4;
  Kernel a(on(1)), b(c);
  std::atomic<bool> hold{true};
  auto busy = b.submit(Priority::Interactive, [&] { while (hold) std::this_thread::sleep_for(1ms); });
  auto ta = a.submit(Priority::Interactive, [&] { int ok = 0; for (int i = 0; i < 4; ++i) ok += b.submit(Priority::Background, [] { return 1; }).wait() == Status::Ok; return ok; });
  CHECK(ta.get() == 4);
  auto t5 = b.submit(Priority::Background, [] { return 1; });
  CHECK(t5.status() != Status::Rejected);
  hold = false;
  t5.wait();
}

// R6: a job's captures are destroyed before its ticket is signalled.
static void r6_captures_before_signal() {
  Kernel k(on(2));
  int early = 0;
  for (int i = 0; i < 50; ++i) {
    auto flag = std::make_shared<std::atomic<bool>>(false);
    // The deleter runs when the job's last capture dies; it is slow to widen
    // the race window. (A capture type with a user-declared destructor would
    // be copied, and the submitter's temporary would set the flag itself.)
    std::shared_ptr<int> token(new int(1), [flag](int *p) { std::this_thread::sleep_for(2ms); *flag = true; delete p; });
    auto t = k.submit(Priority::Interactive, [token = std::move(token)] { return *token; });
    t.wait();
    early += !flag->load();
  }
  CHECK(early == 0);
}

// Round 4 Q1: purging helped jobs must not destroy results under the kernel
// lock (a result whose destructor calls back into the kernel deadlocked).
static Kernel *q1_kernel = nullptr;
struct CallsBack {
  bool live = true;
  CallsBack() = default;
  CallsBack(const CallsBack &) = default;
  CallsBack(CallsBack &&o) noexcept { o.live = false; }
  ~CallsBack() { if (live && q1_kernel) (void)q1_kernel->stats(); }
};
static void q1_purge_outside_lock() {
  Config c = on(1); c.capacity[2] = 4;
  Kernel a(on(1)), b(c);
  q1_kernel = &b;
  std::atomic<bool> hold{true};
  auto busy = b.submit(Priority::Interactive, [&] { while (hold) std::this_thread::sleep_for(1ms); });
  a.submit(Priority::Interactive, [&] { for (int i = 0; i < 4; ++i) b.submit(Priority::Background, [] { return CallsBack{}; }).wait(); }).wait();
  auto t5 = b.submit(Priority::Background, [] { return 1; }); // triggers the purge
  CHECK(t5.status() != Status::Rejected && b.stats().purges == 1);
  hold = false;
  t5.wait();
  q1_kernel = nullptr;
}

// Round 4 Q2: a callable that throws while being moved after admission still
// reaches a terminal state and releases its reservation.
struct ThrowOnMove {
  static inline int moves = 0, throw_at = 0;
  ThrowOnMove() = default;
  ThrowOnMove(const ThrowOnMove &) { if (++moves == throw_at) throw std::runtime_error("copy"); }
  ThrowOnMove(ThrowOnMove &&) { if (++moves == throw_at) throw std::runtime_error("move"); }
  int operator()() const { return 1; }
};
static void q2_throwing_callable() {
  for (int at = 1; at < 6; ++at) {
    ThrowOnMove::moves = 0; ThrowOnMove::throw_at = at;
    Config c = on(1); c.memory_limit = 100; c.memory_in_use = [] { return std::size_t(0); };
    Kernel k(c);
    Options o; o.memory_estimate = 60;
    try { k.submit(Priority::Background, ThrowOnMove{}, o).wait(); } catch (const std::exception &) {}
    auto st = k.stats();
    CHECK(st.submitted == st.completed + st.failed + st.cancelled + st.deadline_missed + st.rejected);
    CHECK(st.memory_reserved == 0);
    ThrowOnMove::throw_at = 0;
    CHECK(k.submit(Priority::Background, [] { return 1; }, o).wait() == Status::Ok);
  }
}

// Round 4 Q3: a lane full of unclaimed jobs is not rescanned on every submit.
static void q3_no_needless_purge() {
  Config c = on(1); c.capacity[2] = 8;
  Kernel k(c);
  std::atomic<bool> hold{true};
  auto busy = k.submit(Priority::Interactive, [&] { while (hold) std::this_thread::sleep_for(1ms); });
  std::this_thread::sleep_for(20ms);
  std::vector<Ticket<int>> keep;
  for (int i = 0; i < 100; ++i) keep.push_back(k.submit(Priority::Background, [] { return 1; }));
  CHECK(k.stats().rejected == 92 && k.stats().purges == 0);
  hold = false;
  for (auto &t : keep) t.wait();
}

// Round 5 S1: a helped job that is still running must not make its lane look
// full (the helped counter moved only after the job finished).
static void s1_helped_counted_at_claim() {
  Config ca = on(1); ca.capacity[2] = 2;
  Kernel a(ca), b(on(1));
  std::atomic<bool> gate{false}, busy{false};
  auto blocker = a.submit(Priority::Interactive, [&] { busy = true; while (!gate) std::this_thread::sleep_for(1ms); });
  while (!busy) std::this_thread::sleep_for(1ms);
  std::atomic<int> inner{int(Status::Pending)};
  auto t1 = a.submit(Priority::Background, [&] { inner = int(a.submit(Priority::Background, [] {}).status()); });
  auto t2 = a.submit(Priority::Background, [] {});
  b.submit(Priority::Interactive, [&] { t1.wait(); }).wait(); // b's worker helps t1
  CHECK(Status(inner.load()) != Status::Rejected);
  gate = true; blocker.wait(); t2.wait();
}

int main() {
  d1_stats_race(); d2_reduce_unwind(); d3_grain_overflow(); d4_admission(); d5_shutdown_from_worker();
  d6_frame_protected(); d7_stats_after_wait(); d8_cross_kernel(); d10_service_lifetime(); d11_misc();
  n1_worker_shutdown_no_deadlock(); n2_cross_kernel_nesting(); n3_dependency_two_workers(); n6_chunk_cap();
  r1_helped_job_outlives_kernel(); r2_deep_chain(); r3_wait_for_timeout_on_worker(); r4_cross_shutdown();
  r5_no_stale_capacity(); r6_captures_before_signal();
  q1_purge_outside_lock(); q2_throwing_callable(); q3_no_needless_purge(); s1_helped_counted_at_claim();
  std::printf("kernel_regression_test: %d/%d checks passed\n", checks - failures, checks);
  return failures ? 1 : 0;
}
