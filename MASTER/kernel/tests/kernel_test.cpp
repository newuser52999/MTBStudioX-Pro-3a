// Adaptive kernel behaviour checks. Exit code 0 only if every check passes.
#include "mtb/kernel/aml_kernel.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

using namespace mtb::kernel;
using namespace std::chrono_literals;
static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static Config on(unsigned n) { Config c; c.enabled = true; c.workers = n; return c; }

static void disabled_is_inline() {
  Kernel k; // default: disabled
  CHECK(!k.enabled());
  const auto caller = std::this_thread::get_id();
  auto t = k.submit(Priority::Background, [&] { return std::this_thread::get_id() == caller; });
  CHECK(t.wait() == Status::Ok && t.get());
  CHECK(k.stats().inline_runs == 1);
}

static void basic_and_void() {
  Kernel k(on(3));
  CHECK(k.enabled() && k.workers() == 3);
  auto a = k.submit(Priority::Interactive, [] { return 6 * 7; });
  int side = 0;
  auto b = k.submit(Priority::Background, [&] { side = 1; });
  CHECK(a.get() == 42);
  CHECK(b.wait() == Status::Ok && side == 1);
}

static void cancel_deadline_failure() {
  Kernel k(on(2));
  std::stop_source src;
  src.request_stop();
  Options o; o.stop = src.get_token();
  bool ran = false;
  CHECK(k.submit(Priority::Interactive, [&] { ran = true; }, o).wait() == Status::Cancelled && !ran);
  Options d; d.deadline = Clock::now() - 1ms;
  CHECK(k.submit(Priority::Interactive, [&] { ran = true; }, d).wait() == Status::DeadlineMissed && !ran);
  auto f = k.submit(Priority::Interactive, []() -> int { throw std::runtime_error("boom"); });
  CHECK(f.wait() == Status::Failed && f.error() == "boom");
  // The worker that ran the failing job is still serving work.
  for (int i = 0; i < 20; ++i) CHECK(k.submit(Priority::Interactive, [i] { return i; }).get() == i);
  CHECK(k.stats().failed == 1);
}

static void cancel_while_queued() {
  Kernel k(on(2));
  std::atomic<bool> release{false};
  auto block = [&] { while (!release) std::this_thread::sleep_for(1ms); };
  auto b1 = k.submit(Priority::Interactive, block), b2 = k.submit(Priority::Interactive, block);
  std::this_thread::sleep_for(20ms);
  std::stop_source src; Options o; o.stop = src.get_token();
  bool ran = false;
  auto q = k.submit(Priority::Interactive, [&] { ran = true; }, o);
  src.request_stop();
  release = true;
  CHECK(q.wait() == Status::Cancelled && !ran);
  b1.wait(); b2.wait();
}

static void overload_policy() {
  // Two workers: worker 0 takes FrameCritical only, worker 1 takes the rest.
  Config c = on(2); c.capacity[1] = 2; c.capacity[2] = 2; c.capacity[0] = 1;
  Kernel k(c);
  std::atomic<bool> release{false};
  auto block = [&] { while (!release) std::this_thread::sleep_for(1ms); return 0; };
  std::vector<Ticket<int>> keep;
  keep.push_back(k.submit(Priority::Interactive, block)); // occupies worker 1
  std::this_thread::sleep_for(20ms);
  for (int i = 0; i < 2; ++i) keep.push_back(k.submit(Priority::Interactive, block)); // fill queue (2)
  auto rej = k.submit(Priority::Interactive, [] { return 1; });
  CHECK(rej.wait() == Status::Rejected);
  Options inl; inl.overflow = Overflow::RunInline;
  CHECK(k.submit(Priority::Interactive, [] { return 2; }, inl).get() == 2);
  keep.push_back(k.submit(Priority::FrameCritical, block)); // occupies worker 0
  std::this_thread::sleep_for(20ms);
  keep.push_back(k.submit(Priority::FrameCritical, block)); // fills FrameCritical queue (1)
  // Frame-critical overflow is never rejected: it runs on the caller.
  const auto caller = std::this_thread::get_id();
  auto fc = k.submit(Priority::FrameCritical, [&] { return int(std::this_thread::get_id() == caller); });
  CHECK(fc.get() == 1);
  release = true;
  for (auto &t : keep) CHECK(t.wait() == Status::Ok);
  CHECK(k.stats().rejected == 1);
}

// Correction check: with one worker, the protected-worker rule must not
// starve Background work.
static void single_worker_runs_background() {
  Kernel k(on(1));
  auto t = k.submit(Priority::Background, [] { return 5; });
  auto s = t.wait_for(2s);
  CHECK(s && *s == Status::Ok);
}

static void protected_worker_serves_frame_work() {
  Kernel k(on(2));
  std::atomic<bool> release{false};
  std::vector<Ticket<int>> bg;
  for (int i = 0; i < 8; ++i)
    bg.push_back(k.submit(Priority::Background, [&] { while (!release) std::this_thread::sleep_for(1ms); return 0; }));
  std::this_thread::sleep_for(20ms);
  const auto t0 = Clock::now();
  auto f = k.submit(Priority::FrameCritical, [] { return 1; });
  auto s = f.wait_for(500ms);
  const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
  CHECK(s && *s == Status::Ok && ms < 50);
  std::printf("frame job latency while background saturated: %.3f ms\n", ms);
  release = true;
  for (auto &t : bg) t.wait();
}

static void memory_admission() {
  std::atomic<std::size_t> used{900};
  Config c = on(2); c.memory_limit = 1000; c.memory_in_use = [&] { return used.load(); };
  Kernel k(c);
  Options o; o.memory_estimate = 200;
  CHECK(k.submit(Priority::Background, [] { return 0; }, o).wait() == Status::Rejected);
  used = 100;
  CHECK(k.submit(Priority::Background, [] { return 0; }, o).wait() == Status::Ok);
  // Interactive work is not subject to background admission.
  used = 900;
  CHECK(k.submit(Priority::Interactive, [] { return 0; }, o).wait() == Status::Ok);
}

static void shutdown_cancels_queue() {
  auto k = std::make_unique<Kernel>(on(1));
  std::atomic<bool> release{false};
  auto b = k->submit(Priority::Interactive, [&] { while (!release) std::this_thread::sleep_for(1ms); });
  std::this_thread::sleep_for(20ms);
  auto q = k->submit(Priority::Interactive, [] { return 1; });
  std::thread r([&] { std::this_thread::sleep_for(30ms); release = true; });
  k->shutdown();
  r.join();
  CHECK(b.wait() == Status::Ok);
  CHECK(q.wait() == Status::Cancelled);
  CHECK(k->submit(Priority::Interactive, [] { return 1; }).wait() == Status::Ok); // shut down => inline
}

static void nested_submit_no_deadlock() {
  Kernel k(on(1));
  auto t = k.submit(Priority::Interactive, [&] { return k.submit(Priority::Interactive, [] { return 3; }).get() + 1; });
  auto s = t.wait_for(2s);
  CHECK(s && *s == Status::Ok && t.get() == 4);
}

static void deterministic_reduce_bitwise() {
  std::vector<double> v(100003);
  for (size_t i = 0; i < v.size(); ++i) v[i] = std::ldexp(double((i * 2654435761u) % 9973) - 4986, int(i % 61) - 30);
  auto chunk = [&](size_t b, size_t e) { double s = 0; for (size_t i = b; i < e; ++i) s += v[i]; return s; };
  auto comb = [](double a, double b) { return a + b; };
  std::uint64_t ref = 0;
  for (unsigned n : {0u, 1u, 2u, 3u, 8u}) {
    Kernel k(n == 0 ? Config{} : on(n));
    for (int rep = 0; rep < 5; ++rep) {
      auto [st, r] = k.deterministic_reduce(v.size(), 4096, 0.0, chunk, comb);
      std::uint64_t bits; std::memcpy(&bits, &r, 8);
      CHECK(st == Status::Ok);
      if (n == 0 && rep == 0) ref = bits;
      CHECK(bits == ref);
    }
  }
  Kernel k(on(2));
  std::stop_source src; src.request_stop();
  CHECK(k.deterministic_reduce(v.size(), 4096, 0.0, chunk, comb, Priority::Interactive, src.get_token()).first == Status::Cancelled);
}

static void cache_limits() {
  BoundedCache<int, std::vector<char>> c(100, [](const int &, const std::vector<char> &v) { return v.size(); });
  CHECK(c.put(1, std::vector<char>(40)) && c.put(2, std::vector<char>(40)));
  CHECK(c.get(1).has_value());          // 1 becomes most recent
  CHECK(c.put(3, std::vector<char>(40))); // evicts 2
  CHECK(!c.get(2) && c.get(1) && c.get(3));
  CHECK(!c.put(4, std::vector<char>(101)));
  CHECK(c.stats().bytes <= 100 && c.stats().evictions == 1 && c.stats().too_large == 1);
  c.invalidate_all();
  CHECK(!c.get(1) && c.stats().stale == 1);
}

static void aml_parity() {
  const char *cases[20] = {"1e16 3.5 -1e16", "-2 1", "0 1 2 3", "1 1 1 1", "0 1", "2 4", "0.5 1 0 0 0 0 0 0 1",
                           "1 0 0 0 1 0", "0", "1 0 0.1", "0.1 0 1 0", "0 1 1 2", "0 4 1 2.5 2.5 2.5 2.5", "3 0 0 2",
                           "1 0 0 0", "0.5", "1 0 0 1", "2 1 2 3", "2 3 1 0 0 1", "0.4"};
  Kernel k(on(2));
  AmlService aml(k, 64 << 20);
  for (unsigned id = 1; id <= 20; ++id) {
    std::istringstream in(cases[id - 1]); std::vector<double> a; double x; while (in >> x) a.push_back(x);
    auto direct = mtb::math10::run(id, a);
    const auto &via = aml.module(id, a).get(); // correction check: must not dangle
    CHECK(via.ok == direct.ok && via.values.size() == direct.values.size());
    CHECK(via.values.empty() || std::memcmp(via.values.data(), direct.values.data(), via.values.size() * 8) == 0);
  }
  std::vector<double> rhs(16 * 16 * 16, 1.0);
  auto direct = mtb::math10::grid(16, 16, 16, rhs);
  auto g1 = aml.grid(16, 16, 16, rhs), g2 = aml.grid(16, 16, 16, rhs);
  CHECK(g1.get().ok && g2.get().ok);
  CHECK(std::memcmp(g1.get().values.data(), direct.values.data(), direct.values.size() * 8) == 0);
  CHECK(std::memcmp(g2.get().values.data(), direct.values.data(), direct.values.size() * 8) == 0);
  auto g3 = aml.grid(16, 16, 16, rhs);
  CHECK(g3.get().ok && aml.cache_stats().hits >= 1);
  aml.invalidate();
  CHECK(aml.grid(16, 16, 16, rhs).get().ok && aml.cache_stats().stale >= 1);
  // Concurrent grid solves (the existing submit_grid allows one at a time).
  std::vector<Ticket<mtb::math10::GridResult>> many;
  for (int i = 0; i < 6; ++i) { auto r = rhs; r[size_t(i)] = 2; many.push_back(aml.grid(16, 16, 16, r)); }
  for (auto &t : many) CHECK(t.get().ok);
  // Invalid input reports failure through the result, as on the direct path.
  auto bad = aml.grid(0, 16, 16, rhs);
  CHECK(bad.wait() == Status::Failed || !bad.get().ok);
}

int main() {
  disabled_is_inline(); basic_and_void(); cancel_deadline_failure(); cancel_while_queued();
  overload_policy(); single_worker_runs_background(); protected_worker_serves_frame_work();
  memory_admission(); shutdown_cancels_queue(); nested_submit_no_deadlock();
  deterministic_reduce_bitwise(); cache_limits(); aml_parity();
  std::printf("kernel_test: %d/%d checks passed\n", checks - failures, checks);
  return failures ? 1 : 0;
}
