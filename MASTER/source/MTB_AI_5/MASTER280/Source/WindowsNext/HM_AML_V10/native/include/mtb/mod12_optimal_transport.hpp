// SPDX-License-Identifier: Apache-2.0
// MTBStudioX V10. Adapted review implementation from supplied module 12.
#pragma once
#include "mtb/core/scalar_traits.hpp"
#include <algorithm>
#include <array>
#include <span>
#include <cstdint>
#include <stdexcept>
#include <vector>
#include <type_traits>
#include <cmath>
namespace mtb::math::mod12 {
using core::ScalarTraits;
using std::size_t;
// Binary specialisation of the LogExpFunctions logaddexp identity.
// A far tail is already accurate to binary64 before adding the leading log.
inline double log_pair(double x,double y) noexcept {
  if(x==y)return x+0x1.62e42fefa39efp-1;
  const double top=x>y?x:y;
  const double gap=std::abs(x-y);
  const double tail=std::exp(-gap);
  return top+(gap>=37 ? tail : std::log1p(tail));
}
template <class S> S log_sum_exp(const std::vector<S> &v) {
  using T = ScalarTraits<S>;
  if (v.empty())
    throw std::invalid_argument("empty");
  if constexpr(std::is_same_v<S,double>){
    if(v.size()==2)return log_pair(v[0],v[1]);
    if(v.size()==1)return v[0];
  }
  S m = *std::max_element(v.begin(), v.end()), s(0);
  for (S x : v)
    s = s + T::exp(x - m);
  return m + T::log(s);
}
template <class S> struct SinkhornResult {
  std::vector<S> plan, f, g;
  S cost{}, regularized_cost{}, marginal_error{};
  size_t iterations = 0;
  bool converged = false;
};
template <class S> void weights(const std::vector<S> &v) {
  S s(0);
  for (S x : v) {
    if (!ScalarTraits<S>::is_finite(x) || x < S(0))
      throw std::invalid_argument("mass");
    s = s + x;
  }
  if (!ScalarTraits<S>::is_finite(s) ||
      ScalarTraits<S>::abs(s - S(1)) > S(1e-12))
    throw std::invalid_argument("unit mass required");
}
template <class S>
SinkhornResult<S>
sinkhorn_log_domain(const std::vector<S> &a, const std::vector<S> &b,
                    const std::vector<S> &C, S eps, S tol = S(1e-12),
                    size_t max_iters = 5000) {
  using T = ScalarTraits<S>;
  weights(a);
  weights(b);
  size_t m = a.size(), n = b.size();
  if (C.size() / n != m || C.size() % n || !max_iters || !T::is_finite(eps) ||
      eps <= S(0) || !T::is_finite(tol) || tol < S(0))
    throw std::invalid_argument("transport inputs");
  for (S c : C)
    if (!T::is_finite(c))
      throw std::invalid_argument("cost");
  SinkhornResult<S> r;
  r.f.resize(m);
  r.g.resize(n);
  r.plan.resize(C.size());
  // Inline the log weights and column totals of a two-by-two problem.
  // The three result vectors remain owned by the caller.
  std::array<S,6> local{};
  std::vector<S> scratch,buf;
  if(m!=2 || n!=2)scratch.resize(m+2*n);
  S* la=scratch.empty()?local.data():scratch.data();
  S* lb=la+m;
  S* col=lb+n;
  const bool binary=std::is_same_v<S,double> && m==2 && n==2 &&
      a[0]>S(0) && a[1]>S(0) && b[0]>S(0) && b[1]>S(0);
  if(!binary)buf.reserve(std::max(m, n));
  for (size_t i = 0; i < m; i++)
    if (a[i] > S(0))
      la[i] = T::log(a[i]);
  for (size_t j = 0; j < n; j++)
    if (b[j] > S(0))
      lb[j] = T::log(b[j]);
  bool symmetric = a == b;
  for (size_t i = 0; symmetric && i < m; ++i)
    for (size_t j = 0; j < i; ++j)
      if (!(C[i * n + j] == C[j * n + i])) {
        symmetric = false;
        break;
      }
  S inv = S(1) / eps;
  for (size_t it = 0; it < max_iters; it++) {
    // Bypass the scratch vector only for complete binary supports.
    auto reduce=[&](const auto& weights,const auto& logs,const auto& dual,
                    size_t start,size_t stride) {
      auto term=[&](size_t k){return logs[k]+(dual[k]-C[start+k*stride])*inv;};
      if constexpr(std::is_same_v<S,double>){
        if(binary)return log_pair(term(0),term(1));
      }
      buf.clear();
      for(size_t k=0;k<weights.size();++k)
        if(weights[k]>S(0))buf.push_back(term(k));
      return log_sum_exp(buf);
    };
    for(size_t i=0;i<m;++i)r.f[i]=-eps*reduce(b,lb,r.g,i*n,1);
    for(size_t j=0;j<n;++j)r.g[j]=-eps*reduce(a,la,r.f,j,n);
    // Enforce equal dual potentials for symmetric self-couplings.
    if (symmetric)
      for (size_t i = 0; i < m; i++)
        r.f[i] = r.g[i] = (r.f[i] + r.g[i]) * S(.5);
    r.iterations = it + 1;
    if (r.iterations % 10 && r.iterations != max_iters)
      continue;
    S er(0), ec(0);
    std::fill_n(col,n,S(0));
    for (size_t i = 0; i < m; i++) {
      S row(0);
      for (size_t j = 0; j < n; j++) {
        S p = (a[i] == S(0) || b[j] == S(0))
                  ? S(0)
                  : T::exp(la[i] + lb[j] +
                           (r.f[i] + r.g[j] - C[i * n + j]) * inv);
        if (!T::is_finite(p))
          throw std::overflow_error("plan");
        r.plan[i * n + j] = p;
        row = row + p;
        col[j] = col[j] + p;
      }
      er = er + T::abs(row - a[i]);
    }
    for (size_t j = 0; j < n; j++)
      ec = ec + T::abs(col[j] - b[j]);
    r.marginal_error = std::max(er, ec);
    if (r.marginal_error <= tol) {
      r.converged = true;
      break;
    }
  }
  S kl(0);
  for (size_t k = 0; k < C.size(); k++) {
    S p = r.plan[k];
    r.cost = r.cost + C[k] * p;
    if (p > S(0))
      kl = kl + p * (T::log(p) - la[k / n] - lb[k % n]);
  }
  r.regularized_cost = r.cost + eps * kl;
  return r;
}
template <class S>
S sinkhorn_divergence(const std::vector<S> &a, const std::vector<S> &b,
                      const std::vector<S> &ab, const std::vector<S> &aa,
                      const std::vector<S> &bb, S e, S tol = S(1e-12),
                      size_t limit = 5000) {
  auto cost = [&](auto &x, auto &y, auto &c) {
    auto r = sinkhorn_log_domain(x, y, c, e, tol, limit);
    if (!r.converged)
      throw std::runtime_error("unconverged");
    return r.regularized_cost;
  };
  return cost(a, b, ab) - S(.5) * (cost(a, a, aa) + cost(b, b, bb));
}
template <class S>
S wasserstein_1d_exact_view(std::span<const S> x, const std::vector<S> &a,
                       std::span<const S> y, const std::vector<S> &b,
                       int p = 2) {
  using T = ScalarTraits<S>;
  weights(a);
  weights(b);
  if (p != 1 && p != 2)
    throw std::invalid_argument("p");
  if(x.size()==1 && y.size()==1 && a.size()==1 && b.size()==1){
    if(!T::is_finite(x[0]) || !T::is_finite(y[0])) throw std::invalid_argument("position");
    const S d=T::abs(x[0]-y[0]);
    const S acc=S(0)+std::min(a[0],b[0])*(p==1 ? d : d*d);
    return p==1 ? acc : T::sqrt(acc);
  }
  auto sort = [](auto &u, auto &w) {
    std::vector<std::pair<S, S>> v;
    if (u.size() != w.size())
      throw std::invalid_argument("positions");
    v.reserve(u.size());
    for (size_t i = 0; i < u.size(); i++) {
      if (!T::is_finite(u[i]))
        throw std::invalid_argument("position");
      v.emplace_back(u[i], w[i]);
    }
    std::sort(v.begin(), v.end(),
              [](auto l, auto r) { return l.first < r.first; });
    return v;
  };
  auto l = sort(x, a), r = sort(y, b);
  size_t i = 0, j = 0;
  S acc(0);
  while (i < l.size() && j < r.size()) {
    auto &[u, s] = l[i];
    auto &[v, t] = r[j];
    S m = std::min(s, t), d = T::abs(u - v);
    acc = acc + m * (p == 1 ? d : d * d);
    s = s - m;
    t = t - m;
    if (s <= S(0))
      i++;
    if (t <= S(0))
      j++;
  }
  return p == 1 ? acc : T::sqrt(acc);
}
template <class S>
S wasserstein_1d_exact(const std::vector<S> &x, const std::vector<S> &a,
                       const std::vector<S> &y, const std::vector<S> &b,
                       int p = 2) {
  return wasserstein_1d_exact_view<S>(x, a, y, b, p);
}
template <class S>
S bures_wasserstein_2d_gaussian(S x, S y, S a, S b, S d, S X, S Y, S A, S B,
                                S D) {
  using T = ScalarTraits<S>;
  S det = a * d - b * b, det2 = A * D - B * B;
  if (!(a >= S(0) && d >= S(0) && A >= S(0) && D >= S(0) && det >= S(0) &&
        det2 >= S(0)))
    throw std::invalid_argument("covariance");
  S tr = a + d + A + D -
         S(2) * T::sqrt(std::max(S(0), a * A + S(2) * b * B + d * D +
                                           S(2) * T::sqrt(det * det2)));
  return T::sqrt((x - X) * (x - X) + (y - Y) * (y - Y) + std::max(S(0), tr));
}
} // namespace mtb::math::mod12
