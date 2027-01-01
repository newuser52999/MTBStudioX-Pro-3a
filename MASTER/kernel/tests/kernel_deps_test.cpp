// A1 (dependencies) and A2 (lifetime) checks for kernel 1.1. Exit 0 only if all pass.
// Long chains also run in isolated processes through bench/dep_chain_probe
// (see run_checks.sh); this file covers behaviour and accounting.
#include "mtb/kernel/adaptive_kernel.hpp"
#include <cstdio>
#include <cstring>
#include <dirent.h>

using namespace mtb::kernel;
using namespace std::chrono_literals;
static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static Config on(unsigned n) { Config c; c.enabled = true; c.workers = n; c.protect_worker0 = false; return c; }
static bool balanced(const Stats &s) {
  return s.submitted == s.completed + s.failed + s.cancelled + s.deadline_missed + s.rejected && s.memory_reserved == 0;
}
static int thread_count() {
  int n = 0;
  if (DIR *d = opendir("/proc/self/task")) { while (auto *e = readdir(d)) n += e->d_name[0] != '.'; closedir(d); }
  return n;
}

// Chains through submit_after complete at every length, with 0 (disabled), 1
// and 2 workers, using no nested waits.
static void a1_chains_after() {
  for (unsigned w : {0u, 1u, 2u})
    for (int n : {511, 512, 513, 900, 3000, 20000}) {
      Kernel k(w ? on(w) : Config{});
      std::vector<Ticket<int>> t(static_cast<std::size_t>(n));
      t[0] = k.submit(Priority::Interactive, [] { return 1; });
      for (int i = 1; i < n; ++i) {
        auto prev = t[std::size_t(i) - 1];
        t[std::size_t(i)] = k.submit_after({prev.dependency()}, Priority::Interactive, [prev] { return prev.get() + 1; });
      }
      auto s = t.back().wait_for(30s);
      CHECK(s && *s == Status::Ok && t.back().get() == n);
      for (auto &x : t) x.wait_for(30s);
      CHECK(balanced(k.stats()) && k.stats().waits_refused == 0);
    }
}

// A synchronous chain deeper than the help limit ends with a recoverable
// error instead of blocking; completed jobs keep their values.
static void a1_sync_limit_recoverable() {
  for (unsigned w : {1u, 2u}) {
    const int n = 900;
    Config c = on(w); c.capacity[1] = n + 16; // all queued: the main thread must not run a chain job
    Kernel k(c);
    std::vector<Ticket<int>> t(static_cast<std::size_t>(n));
    std::atomic<int> started{0};
    std::atomic<bool> go{false};
    for (int i = 0; i < n; ++i)
      t[std::size_t(i)] = k.submit(Priority::Interactive, [&, i] {
        ++started;
        while (!go) std::this_thread::yield();
        return i + 1 < n ? t[std::size_t(i) + 1].get() + 1 : 1;
      });
    while (started.load() < int(w)) std::this_thread::yield();
    go = true;
    auto s = t[0].wait_for(30s);
    CHECK(s && *s == Status::Failed);
    CHECK(t[0].error().find("refused") != std::string::npos);
    int ok = 0;
    for (auto &x : t) { auto r = x.wait_for(30s); ok += r && *r == Status::Ok; }
    CHECK(ok > 0 && t.back().get() == 1); // the tail that ran keeps its value
    CHECK(k.stats().waits_refused >= 1 && balanced(k.stats()));
  }
}

// Errors propagate to dependants (and theirs) without running them.
static void a1_error_propagation() {
  Kernel k(on(2));
  std::atomic<int> ran{0};
  auto a = k.submit(Priority::Interactive, []() -> int { throw std::runtime_error("boom"); });
  auto b = k.submit_after({a.dependency()}, Priority::Interactive, [&] { ++ran; return 1; });
  auto c = k.submit_after({b.dependency()}, Priority::Interactive, [&] { ++ran; return 2; });
  auto ok = k.submit(Priority::Interactive, [] { return 5; });
  auto d = k.submit_after({ok.dependency(), c.dependency()}, Priority::Interactive, [&] { ++ran; return 3; });
  CHECK(b.wait() == Status::Failed && b.error().find("dependency failed") != std::string::npos);
  CHECK(c.wait() == Status::Failed && d.wait() == Status::Failed && ran == 0);
  CHECK(ok.get() == 5);
  CHECK(k.stats().dependency_failed == 3 && balanced(k.stats()));
  // Diamond: both branches Ok.
  auto r = k.submit(Priority::Interactive, [] { return 1; });
  auto l = k.submit_after({r.dependency()}, Priority::Interactive, [r] { return r.get() * 2; });
  auto rr = k.submit_after({r.dependency()}, Priority::Interactive, [r] { return r.get() * 3; });
  auto j = k.submit_after({l.dependency(), rr.dependency()}, Priority::Interactive, [l, rr] { return l.get() + rr.get(); });
  CHECK(j.get() == 5);
}

// Cancellation, deadlines, memory admission and shutdown for dependants.
static void a1_cancel_deadline_shutdown() {
  Config c = on(2); c.memory_limit = 1000; c.memory_in_use = [] { return std::size_t(0); };
  Kernel k(c);
  std::atomic<bool> hold{true};
  auto gate = k.submit(Priority::Interactive, [&] { while (hold) std::this_thread::sleep_for(1ms); return 0; });
  std::stop_source src;
  Options oc; oc.stop = src.get_token();
  auto cancelled = k.submit_after({gate.dependency()}, Priority::Interactive, [] { return 1; }, oc);
  Options od; od.deadline = Clock::now() + 5ms;
  auto late = k.submit_after({gate.dependency()}, Priority::Interactive, [] { return 1; }, od);
  Options om; om.memory_estimate = 600;
  auto mem = k.submit_after({gate.dependency()}, Priority::Background, [] { return 1; }, om);
  CHECK(k.stats().memory_reserved == 600);
  src.request_stop();
  std::this_thread::sleep_for(20ms);
  hold = false;
  CHECK(cancelled.wait() == Status::Cancelled);
  CHECK(late.wait() == Status::DeadlineMissed);
  CHECK(mem.wait() == Status::Ok);
  // A cancelled dependency fails its dependant.
  std::stop_source s2; Options o2; o2.stop = s2.get_token(); s2.request_stop();
  auto dead = k.submit(Priority::Interactive, [] { return 1; }, o2);
  auto after_dead = k.submit_after({dead.dependency()}, Priority::Interactive, [] { return 1; });
  CHECK(after_dead.wait() == Status::Failed && after_dead.error().find("dependency cancelled") != std::string::npos);
  // Dependants released after shutdown finish Cancelled.
  hold = true;
  auto g2 = k.submit(Priority::Interactive, [&] { while (hold) std::this_thread::sleep_for(1ms); return 0; });
  std::this_thread::sleep_for(10ms);
  auto pending = k.submit_after({g2.dependency()}, Priority::Interactive, [] { return 1; }, om);
  std::thread rel([&] { std::this_thread::sleep_for(20ms); hold = false; });
  k.shutdown();
  rel.join();
  CHECK(pending.wait() == Status::Cancelled);
  CHECK(balanced(k.stats()));
}

// Cross-kernel dependencies, and release after the owning kernel is destroyed.
static void a1_cross_kernel() {
  Kernel a(on(1));
  auto b = std::make_unique<Kernel>(on(1));
  auto x = a.submit(Priority::Interactive, [] { return 20; });
  auto y = b->submit_after({x.dependency()}, Priority::Interactive, [x] { return x.get() + 1; });
  CHECK(y.get() == 21);
  std::atomic<bool> hold{true};
  auto g = a.submit(Priority::Interactive, [&] { while (hold) std::this_thread::sleep_for(1ms); return 0; });
  auto orphan = b->submit_after({g.dependency()}, Priority::Interactive, [] { return 1; });
  b.reset(); // destroyed before release
  hold = false;
  CHECK(orphan.wait() == Status::Cancelled);
}

// Wait cycles are refused instead of blocking; a self-wait too.
static void a1_wait_cycles() {
  Kernel k(on(2));
  auto ta = std::make_shared<Ticket<int>>(), tb = std::make_shared<Ticket<int>>();
  std::atomic<int> ready{0};
  std::atomic<bool> go{false};
  *ta = k.submit(Priority::Interactive, [&] { ++ready; while (!go) std::this_thread::yield(); std::this_thread::sleep_for(5ms); return int(tb->wait()); });
  *tb = k.submit(Priority::Interactive, [&] { ++ready; while (!go) std::this_thread::yield(); std::this_thread::sleep_for(5ms); return int(ta->wait()); });
  while (ready < 2) std::this_thread::yield();
  go = true;
  auto sa = ta->wait_for(5s), sb = tb->wait_for(5s);
  CHECK(sa && sb && *sa == Status::Ok && *sb == Status::Ok);
  const int wa = ta->get(), wb = tb->get();
  CHECK((Status(wa) == Status::WaitRefused) != (Status(wb) == Status::WaitRefused)); // exactly one refused
  auto self = std::make_shared<Ticket<int>>();
  std::atomic<bool> have{false};
  *self = k.submit(Priority::Interactive, [&] { while (!have) std::this_thread::yield(); return int(self->wait()); });
  have = true;
  CHECK(Status(self->get()) == Status::WaitRefused);
  CHECK(k.stats().waits_refused >= 2);
}

// A2: destroying a kernel from its own worker, and from another kernel's
// worker while a peer waits back on the caller, neither deadlocks nor
// terminates; every ticket resolves; worker threads are reclaimed.
static void a2_destroy_from_workers() {
  const int base = thread_count();
  {
    auto k = std::make_shared<std::unique_ptr<Kernel>>(std::make_unique<Kernel>(on(2)));
    Kernel *raw = k->get();
    std::atomic<bool> hold{true};
    auto queued_gate = raw->submit(Priority::Interactive, [&] { while (hold) std::this_thread::sleep_for(1ms); return 0; });
    auto killer = raw->submit(Priority::Interactive, [k] { k->reset(); return 1; }); // ~Kernel on its own worker
    auto s = killer.wait_for(5s);
    hold = false;
    CHECK(s && *s == Status::Ok);
    CHECK(queued_gate.wait_for(5s).has_value());
  }
  {
    Kernel a(on(1));
    auto b = std::make_unique<Kernel>(on(1));
    auto a_job = std::make_shared<Ticket<int>>();
    std::atomic<bool> have{false};
    auto b_wait = b->submit(Priority::Interactive, [&] { while (!have) std::this_thread::yield(); return int(a_job->wait()); });
    *a_job = a.submit(Priority::Interactive, [&] { std::this_thread::sleep_for(20ms); b.reset(); return 7; }); // ~B on A's worker
    have = true;
    auto s = a_job->wait_for(5s);
    CHECK(s && *s == Status::Ok && a_job->get() == 7);
    CHECK(b_wait.wait_for(5s).has_value());
  }
  // Reaper joins asynchronously; allow it to finish.
  int now = 0;
  for (int i = 0; i < 200 && (now = thread_count()) > base + 1; ++i) std::this_thread::sleep_for(10ms);
  CHECK(now <= base + 1); // at most the reaper thread remains
}

// A2: repeated and simultaneous shutdown, throwing jobs, queued cancellation,
// destruction in both orders with cross-kernel dependants pending.
static void a2_shutdown_matrix() {
  for (int order = 0; order < 2; ++order) {
    Config c = on(2); c.memory_limit = 1 << 20; c.memory_in_use = [] { return std::size_t(0); };
    auto a = std::make_unique<Kernel>(c), b = std::make_unique<Kernel>(c);
    std::vector<Ticket<int>> all;
    Options o; o.memory_estimate = 1000; o.overflow = Overflow::RunInline;
    std::atomic<bool> hold{true};
    all.push_back(a->submit(Priority::Background, [&] { while (hold) std::this_thread::sleep_for(1ms); return 0; }, o));
    all.push_back(b->submit(Priority::Background, [&] { while (hold) std::this_thread::sleep_for(1ms); return 0; }, o));
    for (int i = 0; i < 50; ++i) {
      all.push_back(a->submit(Priority::Background, [i]() -> int { if (i % 7 == 0) throw std::runtime_error("x"); return i; }, o));
      all.push_back(b->submit_after({all.back().dependency()}, Priority::Background, [i] { return i; }, o));
    }
    std::vector<std::thread> s;
    for (int i = 0; i < 4; ++i) s.emplace_back([&, i] { (i % 2 ? a : b)->shutdown(); });
    std::this_thread::sleep_for(10ms);
    hold = false;
    for (auto &t : s) t.join();
    a->shutdown(); b->shutdown(); // repeated
    const Stats sa = a->stats(), sb = b->stats();
    if (order == 0) { a.reset(); b.reset(); } else { b.reset(); a.reset(); }
    int resolved = 0;
    for (auto &t : all) resolved += t.wait_for(5s).has_value();
    CHECK(resolved == int(all.size()));
    (void)sa; (void)sb;
  }
  // Accounting after everything resolved (kernels alive).
  Config c = on(2); c.memory_limit = 1 << 20; c.memory_in_use = [] { return std::size_t(0); };
  Kernel a(c), b(c);
  std::vector<Ticket<int>> all;
  Options o; o.memory_estimate = 1000;
  for (int i = 0; i < 200; ++i) {
    all.push_back(a.submit(Priority::Background, [i]() -> int { if (i % 5 == 0) throw std::runtime_error("x"); return i; }, o));
    all.push_back(b.submit_after({all.back().dependency()}, Priority::Background, [i] { return i; }, o));
  }
  a.shutdown(); b.shutdown();
  for (auto &t : all) t.wait_for(5s);
  CHECK(balanced(a.stats()) && balanced(b.stats()));
}

// Correction check: stack measurement must see the real stack. Under ASan the
// first version measured a heap "fake stack" local, read 0 bytes and refused
// all helping (kernel_regression_test then hung in r1, kernel_oom_test failed).
static void a1_stack_measure() {
  CHECK(detail::stack_left() >= detail::min_help_stack); // main thread
  Kernel k(on(1));
  auto t = k.submit(Priority::Interactive, [] { return detail::stack_left() >= detail::min_help_stack; });
  CHECK(t.get());
}

int main() {
  a1_stack_measure();
  a1_chains_after(); a1_sync_limit_recoverable(); a1_error_propagation(); a1_cancel_deadline_shutdown();
  a1_cross_kernel(); a1_wait_cycles(); a2_destroy_from_workers(); a2_shutdown_matrix();
  std::printf("kernel_deps_test: %d/%d checks passed\n", checks - failures, checks);
  return failures ? 1 : 0;
}
