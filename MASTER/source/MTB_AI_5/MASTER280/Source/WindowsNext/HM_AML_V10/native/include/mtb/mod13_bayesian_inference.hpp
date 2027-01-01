// SPDX-License-Identifier: Apache-2.0
// MTBStudioX V10. Adapted review implementation from supplied module 13.
#pragma once
#include <initializer_list>
#include <span>
#include <type_traits>
#include "mtb/mod01_high_precision.hpp"
#include "mtb/core/scalar_traits.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>
namespace mtb::math::mod13 {
using core::ScalarTraits;
using std::size_t;
class SplitMix64 {
  uint64_t state;

public:
  explicit SplitMix64(uint64_t seed) : state(seed) {}
  uint64_t next_u64() {
    auto z = state += 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
  }
  double uniform01() {
    return std::min(0x1.fffffffffffffp-1, ((next_u64() >> 11) + .5) * 0x1p-53);
  }
  double normal01() {
    double u = uniform01();
    return std::sqrt(-2 * std::log(u)) *
           std::cos(2 * ScalarTraits<double>::pi() * uniform01());
  }
};
template <class S> struct GaussianPosterior1D {
  S mean, variance, std_dev;
};
// Keep the working arrays off the stack for unrelated module calls.
#if defined(_MSC_VER)
__declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
inline double long_observation_sum(std::span<const double> data) {
  constexpr size_t lanes = 8;
  double hi[lanes]{}, lo[lanes]{}, mass[lanes]{};
  size_t i = 0;
  for (; i + lanes <= data.size(); i += lanes) {
    for (size_t j = 0; j < lanes; ++j) {
      const auto t = mod01::two_sum(hi[j], data[i+j]);
      hi[j] = t.s;
      lo[j] += t.e;
      mass[j] += std::abs(t.e);
    }
  }
  double total = hi[0], error = lo[0], magnitude = mass[0];
  for (size_t j = 1; j < lanes; ++j) {
    const auto t = mod01::two_sum(total, hi[j]);
    total = t.s;
    error += t.e + lo[j];
    magnitude += mass[j] + std::abs(t.e);
  }
  for (; i < data.size(); ++i) {
    const auto t = mod01::two_sum(total, data[i]);
    total = t.s;
    error += t.e;
    magnitude += std::abs(t.e);
  }
  const double result = total + error;
  // Cancellation in the high parts alone is safe. If the result is
  // small even compared with the absolute TwoSum residuals, their own
  // rounding may matter. Recompute with the exact expansion in that case.
  if (std::abs(result) < magnitude)
    return mod01::exact_sum(data);
  return result;
}
// Binary64 observations use Module 1. Short lists fit the local expansion.
// Keep separate lanes for longer lists to avoid a serial dependency chain.
inline double observation_sum(std::span<const double> data) {
  // Zero padding contributes to the posterior sample count but not to
  // the sum. Trim only the local view, leaving the caller's count intact.
  if (data.size() > 8) {
    while (!data.empty() && data.back() == 0.) data = data.first(data.size()-1);
    while (!data.empty() && data.front() == 0.) data = data.subspan(1);
  }
  if (data.empty()) return 0.;
  if (data.size() == 1) return data.front();
  if (data.size() <= 8) return mod01::exact_sum(data);
  return long_observation_sum(data);
}
// Only on severe prior/observation cancellation within the validated runtime
// range. Accumulate the exact product residuals before reducing to binary64.
// This avoids rounding the observation sum before adding the prior term.
#if defined(_MSC_VER)
__declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
inline double cancellation_mean(double m, double v, double obs,
                                std::span<const double> data,
                                double ordinary) {
  if (!(std::abs(m) <= 1e100 && v >= 1e-100 && v <= 1e100 &&
        obs >= 1e-100 && obs <= 1e100 && data.size() <= 253))
    return ordinary;
  mod01::ExactExpansion expansion;
  expansion.reserve(16);
  auto add_product = [&](double x, double y) {
    const auto p = mod01::two_prod(x,y);
    expansion.add(p.s);
    expansion.add(p.e);
  };
  add_product(m,obs);
  for (double x : data) {
    if (!(std::abs(x) <= 1e100)) return ordinary;
    add_product(x,v);
  }
  // The documented range bounds products and the denominator away from overflow.
  return expansion.value() / (obs + static_cast<double>(data.size())*v);
}
template<class S,class V> inline GaussianPosterior1D<S> conjugate_gaussian_1d_view(S m,S v,S obs,const V& data) {
  if (!(v > S(0) && obs > S(0)))
    throw std::invalid_argument("variance");
  S sum(0);
  if constexpr (std::is_same_v<S,double> &&
                requires { std::span<const double>(data); }) {
    sum = observation_sum(std::span<const double>(data));
  } else {
    for (auto x : data) sum = sum + x;
  }
  S var = S(1) / (S(1) / v + S(double(data.size())) / obs);
  if constexpr (std::is_same_v<S,double> &&
                requires { std::span<const double>(data); }) {
    const double prior=m/v, likelihood=sum/obs, numerator=prior+likelihood;
    double mean=numerator*var;
    if (prior!=0. && likelihood!=0. &&
        std::signbit(prior)!=std::signbit(likelihood) &&
        std::abs(numerator)<std::max(std::abs(prior),std::abs(likelihood))/32.)
      mean=cancellation_mean(m,v,obs,std::span<const double>(data),mean);
    return {mean,var,ScalarTraits<S>::sqrt(var)};
  }
  return {(m / v + sum / obs) * var, var, ScalarTraits<S>::sqrt(var)};
}
template<class S> [[nodiscard]] inline GaussianPosterior1D<S> conjugate_gaussian_1d(S m,S v,S obs,const std::vector<S>& data) { return conjugate_gaussian_1d_view<S>(m,v,obs,data); }
template<class S> [[nodiscard]] inline GaussianPosterior1D<S> conjugate_gaussian_1d(S m,S v,S obs,std::initializer_list<S> data) { return conjugate_gaussian_1d_view<S>(m,v,obs,data); }

template <class U, class G, class H>
GaussianPosterior1D<double> laplace_approx_1d(double x, U u, G g, H h,
                                              double tol = 1e-13,
                                              size_t limit = 64) {
  for (size_t i = 0; i < limit; i++) {
    double a = g(x), b = h(x);
    if (!(b > 0) || !std::isfinite(b))
      throw std::domain_error("curvature");
    double d = a / b;
    if (std::abs(a) <= tol && std::abs(d) <= tol)
      return {x, 1 / b, std::sqrt(1 / b)};
    for (int k = 0; k < 40 && u(x - d) > u(x); k++)
      d *= .5;
    x -= d;
  }
  throw std::runtime_error("MAP did not converge");
}
struct HmcConfig {
  double step_size = .15;
  size_t leapfrog_steps = 12, warmup = 400, samples = 2000;
  uint64_t seed = 0x5eed13;
};
using Chain = std::vector<double>;
struct HmcResult {
  std::vector<Chain> chain;
  double accept_rate = 0;
};
template <class U, class G>
HmcResult run_hmc(const Chain &q0, U u, G grad, const HmcConfig &c) {
  size_t n = q0.size();
  if (!n || !c.leapfrog_steps || !c.samples || !(c.step_size > 0) ||
      c.warmup > SIZE_MAX - c.samples)
    throw std::invalid_argument("HMC");
  SplitMix64 rng(c.seed);
  Chain q = q0, p(n), g(n);
  HmcResult r;
  size_t accepted = 0;
  for (size_t t = 0; t < c.warmup + c.samples; t++) {
    auto x = q;
    for (double &v : p)
      v = rng.normal01();
    auto energy = [&] {
      double k = 0;
      for (double v : p)
        k += .5 * v * v;
      return u(x) + k;
    };
    auto kick = [&](double h) {
      grad(x, g);
      if (g.size() != n)
        throw std::invalid_argument("gradient");
      for (size_t i = 0; i < n; i++)
        p[i] -= h * g[i];
    };
    double start = energy();
    kick(.5 * c.step_size);
    for (size_t j = 0; j < c.leapfrog_steps; j++) {
      for (size_t i = 0; i < n; i++)
        x[i] += c.step_size * p[i];
      kick((j + 1 == c.leapfrog_steps ? .5 : 1) * c.step_size);
    }
    double change = start - energy();
    if (std::isfinite(change) &&
        (change >= 0 || std::log(rng.uniform01()) < change)) {
      q = x;
      if (t >= c.warmup)
        accepted++;
    }
    if (t >= c.warmup)
      r.chain.push_back(q);
  }
  r.accept_rate = double(accepted) / c.samples;
  return r;
}
inline double split_rhat(const std::vector<Chain> &chains) {
  if (chains.size() < 2 || chains.front().size() < 4)
    throw std::invalid_argument("chains");
  size_t n = chains.front().size() / 2;
  Chain means;
  double W = 0, grand = 0;
  for (auto &c : chains) {
    if (c.size() != chains.front().size())
      throw std::invalid_argument("lengths");
    for (size_t k : {size_t(0), c.size() - n}) {
      double m = 0;
      for (size_t i = 0; i < n; i++)
        m += c[k + i];
      m /= n;
      means.push_back(m);
      grand += m;
      for (size_t i = 0; i < n; i++)
        W += (c[k + i] - m) * (c[k + i] - m);
    }
  }
  grand /= means.size();
  W /= means.size() * (n - 1);
  double V = 0;
  for (double x : means)
    V += (x - grand) * (x - grand);
  if (!(W > 0))
    return INFINITY;
  return std::sqrt(1. - 1. / n + V / (means.size() - 1) / W);
}
inline double estimate_ess(const Chain &x) {
  size_t n = x.size();
  if (n < 4)
    return 0;
  double m = 0;
  for (double v : x)
    m += v;
  m /= n;
  auto cov = [&](size_t k) {
    double a = 0;
    for (size_t i = k; i < n; i++)
      a += (x[i] - m) * (x[i - k] - m);
    return a;
  };
  double var = cov(0);
  if (!(var > 0))
    return 0;
  double tau = -1;
  for (size_t k = 0; k + 1 < std::min(n, size_t(200)); k += 2) {
    double p = (cov(k) + cov(k + 1)) / var;
    if (p <= 0)
      break;
    tau += 2 * p;
  }
  return n / std::max(1., tau);
}
} // namespace mtb::math::mod13
