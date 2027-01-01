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

// D1: stats() while jobs are in flight must not race (TSan).
static void d1_stats_race() {
  Kernel k(on(2));
  std::atomic<bool> stop{false};
  std::thread poll([&] { while (!stop) (void)k.stats().queue_high_water[1]; });
  std::vector<Ticket<int>> t;
  for (int i = 0; i < 2000; ++i) t.push_back(k.submit(Priority::Interactive, [i] { return i; }, {Clock::time_point::max(), {}, Overflow::RunInline, 0}));
  for (auto &x : t) x.wait();
  stop = true; poll.join();
  CHECK(k.stats().completed == 2000);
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
  CHECK(mtb_hm_run(9, nullptr, 1, out, 2, &n) == -2);
}

int main() {
  d1_stats_race(); d2_reduce_unwind(); d3_grain_overflow(); d4_admission(); d5_shutdown_from_worker();
  d6_frame_protected(); d7_stats_after_wait(); d8_cross_kernel(); d10_service_lifetime(); d11_misc();
  std::printf("kernel_regression_test: %d/%d checks passed\n", checks - failures, checks);
  return failures ? 1 : 0;
}
