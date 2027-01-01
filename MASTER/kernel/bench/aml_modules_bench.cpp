// Per-module latency for HM AML V10 small real-time calls (single thread).
// Inputs are the 20 verify.py cases. Cold = first call in process.
// Output: one CSV row per module: id,cold_ns,median_ns,p95_ns,ok
#include "runtime.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

static const char *kCases[20] = {
    "1e16 3.5 -1e16", "-2 1", "0 1 2 3", "1 1 1 1", "0 1", "2 4",
    "0.5 1 0 0 0 0 0 0 1", "1 0 0 0 1 0", "0", "1 0 0.1", "0.1 0 1 0",
    "0 1 1 2", "0 4 1 2.5 2.5 2.5 2.5", "3 0 0 2", "1 0 0 0", "0.5",
    "1 0 0 1", "2 1 2 3", "2 3 1 0 0 1", "0.4"};

static std::vector<double> parse(const char *s) {
  std::istringstream in(s);
  std::vector<double> v;
  double x;
  while (in >> x) v.push_back(x);
  return v;
}

int main(int argc, char **argv) {
  const int reps = argc > 1 ? std::atoi(argv[1]) : 2000;
  using clk = std::chrono::steady_clock;
  std::printf("module,cold_ns,median_ns,p95_ns,ok\n");
  for (unsigned id = 1; id <= 20; ++id) {
    const auto args = parse(kCases[id - 1]);
    auto t0 = clk::now();
    auto first = mtb::math10::run(id, args);
    const double cold = std::chrono::duration<double, std::nano>(clk::now() - t0).count();
    std::vector<double> t(reps);
    volatile double sink = 0;
    for (int i = 0; i < reps; ++i) {
      auto a = clk::now();
      auto r = mtb::math10::run(id, args);
      t[i] = std::chrono::duration<double, std::nano>(clk::now() - a).count();
      if (!r.values.empty()) sink = sink + r.values[0];
    }
    std::sort(t.begin(), t.end());
    std::printf("%u,%.0f,%.0f,%.0f,%d\n", id, cold, t[reps / 2],
                t[std::min<size_t>(reps - 1, size_t(reps * 0.95))], first.ok ? 1 : 0);
  }
  return 0;
}
