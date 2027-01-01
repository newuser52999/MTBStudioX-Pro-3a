// © 2026 MTBSTUDIOX
#pragma once
#include "geometry.hpp"
#include "precision70.hpp"
namespace mtb::physics45::advanced::network {
// Each row of J has only two nonzero three-component blocks, -n and n.
struct Row {
  size_t a, b;
  V n;
  double compliance, rhs;
};
struct Result {
  unsigned iterations{};
  double residual{};
  std::vector<double> lambda;
};
// Jacobi-preconditioned CG on J M^-1 J^T + compliance/h².
// No dense matrix or per-iteration allocation. Publish only on a fresh
// residual check. Empty result means use the ordinary sequential solver.
inline std::optional<Result> solve(const std::vector<Row> &rows,
                                   const std::vector<double> &inv,
                                   unsigned limit) {
  using namespace sdkcore::precise;
  auto n = rows.size();
  if (!n || n > 4096 || inv.size() > Runtime::max_bodies || !limit ||
      limit > 64)
    return {};
  for (double w : inv)
    if (!std::isfinite(w) || w < 0)
      return {};
  std::vector<double> x(n), r(n), z(n), p(n), ap(n), di(n);
  std::vector<V> acc(inv.size());
  double scale = 0;
  for (size_t i = 0; i < n; ++i) {
    auto &a = rows[i];
    if (a.a >= inv.size() || a.b >= inv.size() || a.a == a.b || !finite(a.n) ||
        std::abs(dot3(a.n, a.n) - 1) > 1e-12 || !(a.compliance > 0) ||
        !std::isfinite(a.rhs))
      return {};
    double w = inv[a.a] + inv[a.b];
    if (!(w > 0 && std::isfinite(w + a.compliance)))
      return {};
    di[i] = 1 / (w + a.compliance);
    scale = std::max(scale, std::abs(a.rhs));
    r[i] = a.rhs;
  }
  if (!scale)
    return Result{0, 0, std::move(x)};
  for (size_t i = 0; i < n; i++) {
    r[i] /= scale;
    p[i] = z[i] = r[i] * di[i];
  }
  auto inner = [&](auto &a, auto &b) {
    Sum s;
    for (size_t i = 0; i < n; i++)
      s.product(a[i], b[i]);
    return s.value();
  };
  auto apply = [&](auto &u) {
    std::fill(acc.begin(), acc.end(), V{});
    for (size_t i = 0; i < n; i++) {
      auto &a = rows[i];
      auto v = a.n * u[i];
      acc[a.a] = acc[a.a] - v;
      acc[a.b] = acc[a.b] + v;
    }
    for (size_t i = 0; i < n; i++) {
      auto &a = rows[i];
      ap[i] = std::fma(a.compliance, u[i],
                       dot3(a.n, acc[a.b] * inv[a.b] - acc[a.a] * inv[a.a]));
    }
  };
  double rho = inner(r, z);
  for (unsigned k = 1; k <= limit; k++) {
    apply(p);
    double den = inner(p, ap);
    if (!(rho > 0 && den > 0 && std::isfinite(rho) && std::isfinite(den)))
      return {};
    double step = rho / den, peak = 0;
    for (size_t i = 0; i < n; i++) {
      x[i] = std::fma(step, p[i], x[i]);
      r[i] = std::fma(-step, ap[i], r[i]);
      peak = std::max(peak, std::abs(r[i]));
      z[i] = di[i] * r[i];
    }
    if (peak <= 5e-14 || k == limit) {
      for (auto &v : x)
        v *= scale;
      apply(x);
      double error = 0;
      for (size_t i = 0; i < n; i++) {
        if (!std::isfinite(ap[i]) || !std::isfinite(x[i]))
          return {};
        error = std::max(error, std::abs(rows[i].rhs - ap[i]));
      }
      if (error <= 1e-13 * scale)
        return Result{k, error, std::move(x)};
      return {};
    }
    double next = inner(r, z);
    for (size_t i = 0; i < n; i++)
      p[i] = std::fma(next / rho, p[i], z[i]);
    rho = next;
  }
  return {};
}
} // namespace mtb::physics45::advanced::network
