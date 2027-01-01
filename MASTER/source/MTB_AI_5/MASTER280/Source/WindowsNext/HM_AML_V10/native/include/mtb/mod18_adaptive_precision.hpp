// SPDX-License-Identifier: Apache-2.0
// MTBStudioX V10. Adapted review implementation from supplied module 18.
#pragma once
#include <span>
#include <initializer_list>
#include "mtb/core/scalar_traits.hpp"
#include "mtb/mod17_numerical_stability.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>
namespace mtb::math::mod18 {
using core::ScalarTraits;
using mod01::dd;
using std::size_t;
enum class PrecisionTier {
  Binary64Fast = 53,
  NeumaierCompensated = 64,
  DoubleDouble106 = 106,
  ExactExpansion = 1024
};
struct AdaptiveSumResult {
  dd value;
  double condition_number;
  PrecisionTier selected_tier;
};
inline AdaptiveSumResult adaptive_precision_sum_view(std::span<const double> v,
                                                double tol = 1e-14) {
  if (!(tol > 0))
    throw std::invalid_argument("tolerance");
  double a = 0, s = 0, c = 0;
  for (double x : v) {
    a += std::abs(x);
    double t = s + x;
    c += std::abs(s) >= std::abs(x) ? (s - t) + x : (x - t) + s;
    s = t;
  }
  double k = s + c == 0 ? 1e300 : a / std::abs(s + c);
  using P = PrecisionTier;
  if (k * 0x1p-53 * v.size() <= tol * .1)
    return {dd(s), k, P::Binary64Fast};
  if (k * 0x1p-53 <= tol * 10)
    return {dd(s + c), k, P::NeumaierCompensated};
  if (k * 0x1p-104 <= tol * .1) {
    dd d(0);
    for (double x : v)
      d = d + dd(x);
    return {d, k, P::DoubleDouble106};
  }
  return {dd(mod01::exact_sum(v)), k, P::ExactExpansion};
}
inline AdaptiveSumResult adaptive_precision_sum(const std::vector<double>& v,double tol=1e-14){
  return adaptive_precision_sum_view(v,tol);
}
inline AdaptiveSumResult adaptive_precision_sum(std::initializer_list<double> v,double tol=1e-14){
  return adaptive_precision_sum_view({v.begin(),v.size()},tol);
}

struct RefinementResult {
  std::vector<dd> x;
  double initial_rel_err_est = INFINITY, final_rel_residual = INFINITY;
  size_t iterations = 0;
  bool converged = false;
};
inline RefinementResult
mixed_precision_iterative_refinement(const std::vector<dd> &A,
                                     const std::vector<dd> &b, size_t n,
                                     double tol = 1e-15, size_t limit = 25) {
  if (!n || A.size() / n != n || A.size() % n || b.size() != n || !(tol > 0))
    throw std::invalid_argument("matrix");
  RefinementResult r;
  std::vector<double> a, rhs;
  double bn = 0;
  for (auto v : A)
    a.push_back(v.to_double());
  for (auto v : b) {
    rhs.push_back(v.to_double());
    bn = std::hypot(bn, v.to_double());
  }
  auto lu = mod17::lu_factor(a, n);
  if (lu.singular)
    return r;
  for (double v : mod17::lu_solve(lu, rhs, false))
    r.x.emplace_back(v);
  for (;;) {
    double norm = 0;
    for (size_t i = 0; i < n; i++) {
      dd s(0);
      for (size_t j = 0; j < n; j++)
        s = s + A[i * n + j] * r.x[j];
      rhs[i] = (b[i] - s).to_double();
      norm = std::hypot(norm, rhs[i]);
    }
    r.final_rel_residual = norm / std::max(bn, 1e-300);
    if (!r.iterations)
      r.initial_rel_err_est = r.final_rel_residual;
    r.converged = r.final_rel_residual <= tol;
    if (r.converged || r.iterations >= limit || !std::isfinite(norm))
      break;
    auto dx = mod17::lu_solve(lu, rhs, false);
    for (size_t i = 0; i < n; i++)
      r.x[i] = r.x[i] + dd(dx[i]);
    r.iterations++;
  }
  return r;
}
struct PolyEvalResult {
  dd value;
  bool promoted_to_dd = false;
  double cond_est = 1;
};
inline PolyEvalResult adaptive_horner_view(std::span<const double> a, double x,
                                      double tol = 1e-13) {
  if (a.empty())
    return {dd(0)};
  double p = 0, m = 0;
  for (auto i = a.rbegin(); i != a.rend(); i++) {
    p = p * x + *i;
    m = m * std::abs(x) + std::abs(*i);
  }
  double k = p == 0 ? 1e300 : m / std::abs(p);
  if (k * 2 * a.size() * 0x1p-53 <= tol)
    return {dd(p), false, k};
  dd v(0);
  for (auto i = a.rbegin(); i != a.rend(); i++)
    v = v * dd(x) + dd(*i);
  return {v, true, k};
}
inline PolyEvalResult adaptive_horner(const std::vector<double> &a, double x,
                                      double tol = 1e-13) {
  return adaptive_horner_view(a, x, tol);
}
} // namespace mtb::math::mod18
