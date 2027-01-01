// Frame impact of background AI/maths work on a 120 Hz frame thread.
// Each tick does real HM AML V10 work (rotation blend, autodiff, pair and
// Gaussian modules) then sleeps until the next tick. Background work is a
// continuous stream of 32^3 grid solves (~40 ms each).
//
// usage: frame_impact_bench MODE SECONDS [WORKERS]
//   none     - no background work (reference)
//   thread   - one std::thread per background job, 4 in flight (BackgroundJob pattern)
//   existing - mtb::math10::submit_grid single-slot path (busy => skip)
//   kernel   - adaptive kernel, Background priority, WORKERS workers
// Output (one CSV row): mode,ticks,work_p50_us,work_p95_us,work_p99_us,work_max_us,
//   late_ticks,late_pct,tick_p99_us,hitches(>1.5x period),bg_solves,peak_rss_kb
#include "mtb/kernel/aml_kernel.hpp"
#include <sys/resource.h>
#include <cstdio>
#include <cstring>
#include <list>
#include <thread>

using namespace mtb;
using Clock = std::chrono::steady_clock;

static double frame_work() {
  double acc = 0;
  for (int i = 0; i < 50; ++i) {
    const double t = (i % 10) / 10.0;
    auto r7 = math10::run(7, {t, 1, 0, 0, 0, 0, 0, 0, 1});
    auto r9 = math10::run(9, {t});
    auto r13 = math10::run(13, {0, 4, 1, 2.5, 2.5, 2.5, 2.5});
    auto r14 = math10::run(14, {3, t, 0, 2});
    acc += r7.values[0] + r9.values[1] + r13.values[0] + r14.values[0];
  }
  return acc;
}

int main(int argc, char **argv) {
  const std::string mode = argc > 1 ? argv[1] : "none";
  const double seconds = argc > 2 ? std::atof(argv[2]) : 3;
  const unsigned workers = argc > 3 ? unsigned(std::atoi(argv[3])) : 1;
  const auto period = std::chrono::nanoseconds(8'333'333);
  math10::Values rhs(32 * 32 * 32);
  for (size_t i = 0; i < rhs.size(); ++i) rhs[i] = double((i * 2654435761u) % 1000) / 1000.0;

  std::atomic<bool> stop{false};
  std::atomic<long> solves{0};
  std::thread producer;
  std::unique_ptr<kernel::Kernel> k;
  std::unique_ptr<kernel::AmlService> aml;

  if (mode == "thread") {
    producer = std::thread([&] {
      std::list<std::thread> live;
      while (!stop) {
        while (live.size() < 4) live.emplace_back([&] { if (math10::grid(32, 32, 32, rhs).ok) ++solves; });
        live.front().join(); live.pop_front();
      }
      for (auto &t : live) t.join();
    });
  } else if (mode == "existing") {
    producer = std::thread([&] {
      while (!stop) {
        try { auto f = math10::submit_grid(32, 32, 32, rhs); if (f.get().ok) ++solves; }
        catch (const std::exception &) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
      }
    });
  } else if (mode == "kernel") {
    kernel::Config c; c.enabled = true; c.workers = workers;
    k = std::make_unique<kernel::Kernel>(c);
    aml = std::make_unique<kernel::AmlService>(*k);
    producer = std::thread([&] {
      std::list<kernel::Ticket<math10::GridResult>> live;
      while (!stop) {
        while (live.size() < 4) live.push_back(aml->grid(32, 32, 32, rhs));
        if (live.front().wait() == kernel::Status::Ok && live.front().get().ok) ++solves;
        live.pop_front();
      }
      for (auto &t : live) t.wait();
    });
  } else if (mode != "none") {
    std::fprintf(stderr, "unknown mode\n");
    return 2;
  }

  std::this_thread::sleep_for(std::chrono::milliseconds(200)); // let background reach steady state
  std::vector<double> work, tick;
  volatile double sink = 0;
  long late = 0;
  auto next = Clock::now() + period;
  const auto end = Clock::now() + std::chrono::duration<double>(seconds);
  auto prev = Clock::now();
  while (Clock::now() < end) {
    const auto a = Clock::now();
    sink = sink + frame_work();
    const auto b = Clock::now();
    work.push_back(std::chrono::duration<double, std::micro>(b - a).count());
    if (b > next) ++late;
    std::this_thread::sleep_until(next);
    next += period;
    const auto now = Clock::now();
    tick.push_back(std::chrono::duration<double, std::micro>(now - prev).count());
    prev = now;
    if (now > next) next = now + period; // drop missed ticks instead of bursting
  }
  stop = true;
  producer.joinable() ? producer.join() : void();
  if (k) k->shutdown();
  auto pct = [](std::vector<double> v, double p) { std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, size_t(v.size() * p))]; };
  long hitches = 0;
  for (double t : tick) hitches += t > 1.5 * 8333.333;
  rusage ru{}; getrusage(RUSAGE_SELF, &ru);
  std::printf("%s,%zu,%.1f,%.1f,%.1f,%.1f,%ld,%.2f,%.1f,%ld,%ld,%ld\n", mode.c_str(), work.size(), pct(work, .5), pct(work, .95),
              pct(work, .99), pct(work, 1), late, 100.0 * late / work.size(), pct(tick, .99), hitches, solves.load(), ru.ru_maxrss);
}
