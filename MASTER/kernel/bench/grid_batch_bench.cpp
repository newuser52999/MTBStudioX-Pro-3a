// Large-batch latency of the existing HM AML V10 grid solver (unchanged path).
// Prints: n,method,median_ms,p95_ms,iterations,relative_residual,ok
#include "runtime.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

int main(int argc, char **argv) {
  const int reps = argc > 1 ? std::atoi(argv[1]) : 5;
  using namespace mtb::math10;
  const char *names[] = {"MatrixFree", "SparseAuto", "IC0", "AMG"};
  std::printf("n,method,median_ms,p95_ms,iterations,relative_residual,ok\n");
  for (unsigned n : {8u, 16u, 32u, 48u}) {
    Values rhs(size_t(n) * n * n);
    for (size_t i = 0; i < rhs.size(); ++i) rhs[i] = double((i * 2654435761u) % 1000) / 1000.0;
    for (int m = 0; m < 4; ++m) {
      std::vector<double> t;
      GridResult last;
      grid(n, n, n, rhs, GridMethod(m));  // warm-up
      for (int r = 0; r < reps; ++r) {
        auto a = std::chrono::steady_clock::now();
        last = grid(n, n, n, rhs, GridMethod(m));
        t.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count());
      }
      std::sort(t.begin(), t.end());
      std::printf("%u,%s,%.3f,%.3f,%d,%.3g,%d\n", n, names[m], t[t.size() / 2],
                  t[std::min(t.size() - 1, size_t(t.size() * 0.95))], last.iterations,
                  last.relative_residual, last.ok ? 1 : 0);
      std::fflush(stdout);
    }
  }
}
