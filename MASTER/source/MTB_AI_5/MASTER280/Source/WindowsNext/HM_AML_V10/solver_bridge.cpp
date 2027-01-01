#include "mtb/linalg/solvers.hpp"
#include "runtime.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
namespace mtb::math10 {
using namespace mtb::linalg;
namespace {
void check(bool ok) {
  if (!ok)
    throw std::invalid_argument("invalid solver input");
}
using Matrix = CsrMatrix<double>;
void valid(const Values &b) {
  for (double v : b)
    check(std::isfinite(v) && std::abs(v) <= 1e100);
}
GridResult solve_system(const LinearOperator &op, const Values &b,
                        PrecondKind k = PrecondKind::Auto) {
  valid(b);
  double scale = 0;
  for (double v : b)
    scale = std::max(scale, std::abs(v));
  Values rhs = b, x(b.size());
  if (scale > 0)
    for (auto &v : rhs)
      v /= scale;
  SolverConfig cfg;
  cfg.precond = k;
  cfg.rel_tol = 1e-9;
  cfg.abs_tol = 0;
  cfg.backend = BackendTarget::CpuOpenMP;
  AdaptiveSolver solver(cfg);
  const auto stats = solver.solve(op, rhs, x);
  const char *name = stats.precond_used == PrecondKind::Jacobi        ? "Jacobi"
                     : stats.precond_used == PrecondKind::ParallelIC0 ? "IC(0)"
                                                                      : "AMG";
  for (double &v : x) {
    v *= scale;
    check(std::isfinite(v));
  }
  // Recheck the original unscaled equation including conversion back to output.
  Values ax(x.size());
  op.apply(x, ax, BackendTarget::CpuOpenMP);
  double nr = 0, nb = 0;
  for (size_t i = 0; i < x.size(); i++) {
    double r = scale ? (b[i] - ax[i]) / scale : ax[i];
    nr += r * r;
    nb += rhs[i] * rhs[i];
  }
  const double rel = std::sqrt(nr / std::max(1., nb));
  if (!stats.converged || !(rel <= 1e-8))
    return {false, {}, name, "true residual check failed", stats.iterations,
            rel};
  return {true, std::move(x), name, {}, stats.iterations, rel};
}
Result small(std::shared_ptr<Matrix> mat, const Values &b) {
  auto r = solve_system(CsrOperator(std::move(mat)), b, PrecondKind::Jacobi);
  return {r.ok, std::move(r.values), r.error};
}
void dimensions(unsigned x, unsigned y, unsigned z, size_t n) {
  check(x && y && z && x <= 1000000u / y / z && x * y * z == n);
}
} // namespace
GridResult grid(unsigned nx, unsigned ny, unsigned nz, const Values &b,
                GridMethod m) {
  try {
    dimensions(nx, ny, nz, b.size());
    MatrixFreeLaplacian3D op(nx, ny, nz);
    if (m == GridMethod::MatrixFree)
      return solve_system(op, b);
    check(m == GridMethod::SparseAuto || m == GridMethod::IC0 ||
          m == GridMethod::AMG);
    return solve_system(CsrOperator(op.materialize_csr()), b,
                        m == GridMethod::IC0   ? PrecondKind::ParallelIC0
                        : m == GridMethod::AMG ? PrecondKind::AlgebraicMultigrid
                                               : PrecondKind::Auto);
  } catch (const std::exception &e) {
    return {false, {}, "", e.what()};
  }
}
// One outstanding worker job. A packaged_task future can be discarded without
// waiting. The static owner joins at shutdown before the memory tracker is
// destroyed.
std::future<GridResult> submit_grid(unsigned x, unsigned y, unsigned z,
                                    Values b, GridMethod m) {
  dimensions(x, y, z, b.size());
  (void)UmaMemoryBudget::global();
  static std::mutex dispatch;
  std::lock_guard lock(dispatch);
  static std::atomic<bool> busy{false};
  struct Owner {
    std::thread t;
    void join(){ if(t.joinable()) t.join(); }
    ~Owner(){ join(); }
  };
  static Owner worker;
  if (busy.exchange(true))
    throw std::runtime_error("grid worker busy");
  try {
    worker.join();
    std::packaged_task<GridResult()> task(
        [=, rhs = std::move(b)] {
          struct Release { ~Release(){busy=false;} } release;
          return grid(x, y, z, rhs, m);
        });
    auto out = task.get_future();
    worker.t = std::thread(std::move(task));
    return out;
  } catch (...) {
    busy = false;
    throw;
  }
}
Result diffuse(unsigned w, unsigned h, const Values &b, double s) {
  try {
    dimensions(w, h, 1, b.size());
    check(s >= 0 && s <= 32 && b.size() <= 65536);
    for (double v : b)
      check(v >= 0);
    std::vector<int> rp{0}, ci;
    Values a;
    for (unsigned i = 0; i < b.size(); ++i) {
      unsigned x = i % w, y = i / w;
      auto add = [&](unsigned j, double v) {
        ci.push_back(int(j));
        a.push_back(v);
      };
      if (y)
        add(i - w, -s);
      if (x)
        add(i - 1, -s);
      add(i, 1 + s * ((x > 0) + (x + 1 < w) + (y > 0) + (y + 1 < h)));
      if (x + 1 < w)
        add(i + 1, -s);
      if (y + 1 < h)
        add(i + w, -s);
      rp.push_back(int(a.size()));
    }
    return small(std::make_shared<Matrix>(int(b.size()), int(b.size()),
                                          std::move(rp), std::move(ci),
                                          std::move(a)),
                 b);
  } catch (const std::exception &e) {
    return {false, {}, e.what()};
  }
}
Result drag(double vx, double vy, double nx, double ny, double rate) {
  try {
    double norm = std::hypot(nx, ny);
    check(std::isfinite(norm) && norm > 0 && rate >= 0 && rate <= 12000);
    nx /= norm;
    ny /= norm;
    double d = rate / 120., c = d * nx * ny;
    return small(std::make_shared<Matrix>(
                     2, 2, std::vector<int>{0, 2, 4},
                     std::vector<int>{0, 1, 0, 1},
                     Values{1 + d * nx * nx, c, c, 1 + d * ny * ny}),
                 {vx, vy});
  } catch (const std::exception &e) {
    return {false, {}, e.what()};
  }
}
} // namespace mtb::math10
