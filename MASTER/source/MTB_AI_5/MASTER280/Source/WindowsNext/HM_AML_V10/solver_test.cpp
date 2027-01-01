#include "mtb/linalg/solvers.hpp"
#include "runtime.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#define VERIFY(x)                                                              \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(#x);                                            \
  } while (false)
int main(int argc, char **) {
  using namespace mtb::math10;
  using namespace mtb::linalg;
  auto &budget = UmaMemoryBudget::global();
  const auto before = budget.current();
  {
    // Symmetric but indefinite. IC(0) must stop when no permitted shift
    // succeeds.
    auto bad = std::make_shared<CsrMatrix<double>>(
        2, 2, std::vector<int>{0, 2, 4}, std::vector<int>{0, 1, 0, 1},
        Values{1, 1e7, 1e7, 1});
    CsrOperator op(bad);
    SolverConfig config;
    config.precond=PrecondKind::ParallelIC0;
    AdaptiveSolver solver(config);
    bool rejected = false;
    try {
      solver.setup_preconditioner(op);
    } catch (const std::runtime_error &) {
      rejected = true;
    }
    VERIFY(rejected);
    MatrixFreeLaplacian3D good(1, 1, 1);
    Values x{0};
    VERIFY(solver.solve(good, Values{12}, x).converged &&
           std::abs(x[0] - 2) < 1e-12);
  }
  VERIFY(budget.current() == before);
  for (int i = 0; i < 8; ++i) {
    auto f = submit_grid(1, 1, 1, {double(i) * 6});
    auto r = f.get();
    VERIFY(r.ok && std::abs(r.values.front() - i) < 1e-12);
  }
  auto light = diffuse(8, 8, Values(64, 2), 2);
  VERIFY(light.ok);
  for (double v : light.values)
    VERIFY(std::abs(v - 2) < 1e-7);
  VERIFY(!diffuse(8, 8, Values(64, 1), -1).ok);
  VERIFY(!drag(1, 1, 1, 1, -1).ok);
  VERIFY(!grid(1, 1, 1, {1e101}).ok);
  VERIFY(!grid(0xffffffffu, 0xffffffffu, 0xffffffffu, {}).ok);
  auto tiny = grid(1, 1, 1, {6e-120});
  VERIFY(tiny.ok && std::abs(tiny.values[0] / 1e-120 - 1) < 1e-12);
  std::cout << "PASS factorisation rejection, recovery, memory accounting, "
               "worker reuse, input bounds and rescaling\n";
  if (argc > 1) {
    auto start = std::chrono::steady_clock::now();
    auto job =
        submit_grid(100, 100, 100, Values(1000000, 1), GridMethod::SparseAuto);
    bool busy = false;
    try {
      auto extra = submit_grid(1, 1, 1, {1});
    } catch (const std::runtime_error &) {
      busy = true;
    }
    VERIFY(busy);
    auto result = job.get();
    std::cout << "1M cells, " << result.method << ", iterations "
              << result.iterations << ", residual " << result.relative_residual
              << ", seconds "
              << std::chrono::duration<double>(
                     std::chrono::steady_clock::now() - start)
                     .count()
              << ", " << result.error << "\n";
    VERIFY(result.ok && result.method == "AMG" &&
           result.relative_residual <= 1e-8);
    VERIFY(budget.current() == before);
  }
}
