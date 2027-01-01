// SPDX-License-Identifier: Apache-2.0
// MTBStudioX V10. Adapted review implementation from supplied module 16.
#pragma once
#include "mtb/core/scalar_traits.hpp"
#include "mtb/mod13_bayesian_inference.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>
namespace mtb::math::mod16 {
using core::ScalarTraits;
using std::size_t;
inline double radical_inverse(uint64_t n, uint64_t b) {
  if (b < 2)
    throw std::invalid_argument("base");
  if (b==2 && n<256) {
    static constexpr auto reversed=[](){
      std::array<unsigned char,256> table{};
      for(unsigned i=1;i<256;++i)
        table[i]=static_cast<unsigned char>((table[i>>1]>>1)|((i&1)<<7));
      return table;
    }();
    return reversed[static_cast<unsigned>(n)]*(1./256.);
  }
  double s = 0, f = 1;
  for (; n; n /= b) {
    f /= b;
    s += f * (n % b);
  }
  return std::min(s, 0x1.fffffffffffffp-1);
}
inline std::array<double, 4> halton_4d(uint64_t i) {
  return {radical_inverse(i, 2), radical_inverse(i, 3), radical_inverse(i, 5),
          radical_inverse(i, 7)};
}
struct Sobol2D {
  uint32_t x = 0, y = 0, n = 0;
  std::array<uint32_t, 32> v1{};
  Sobol2D() {
    v1[0] = 1u << 31;
    v1[1] = 3u << 30;
    for (int k = 2; k < 32; k++)
      v1[k] = v1[k - 1] ^ v1[k - 2] ^ (v1[k - 2] >> 2);
  }
  std::array<double, 2> next() {
    if (n == UINT32_MAX)
      throw std::overflow_error("sequence exhausted");
    unsigned c = 0;
    for (auto j = n++; j & 1; j >>= 1)
      c++;
    x ^= 1u << (31 - c);
    y ^= v1[c];
    return {x * 0x1p-32, y * 0x1p-32};
  }
};
template <class S> S norm_pdf(S x) {
  using T = ScalarTraits<S>;
  return T::exp(S(-.5) * x * x) / T::sqrt(S(2) * T::pi());
}
// Acklam approximation followed by two Halley steps on the lower tail.
inline double norm_inv_cdf(double p) {
  if (!(p > 0 && p < 1))
    throw std::invalid_argument("probability");
  double t = std::min(p, 1 - p), x;
  if (t < .02425) {
    double q = std::sqrt(-2 * std::log(t));
    x = (((((-.007784894002430293 * q - .3223964580411365) * q -
            2.400758277161838) *
               q -
           2.549732539343734) *
              q +
          4.374664141464968) *
             q +
         2.938163982698783) /
        ((((.007784695709041462 * q + .3224671290700398) * q +
           2.445134137142996) *
              q +
          3.754408661907416) *
             q +
         1);
  } else {
    double q = t - .5, r = q * q;
    x = (((((-39.69683028665376 * r + 220.9460984245205) * r -
            275.9285104469687) *
               r +
           138.357751867269) *
              r -
          30.66479806614716) *
             r +
         2.506628277459239) *
        q /
        (((((-54.47609879822406 * r + 161.5858368580409) * r -
            155.6989798598866) *
               r +
           66.80131188771972) *
              r -
          13.28068155288572) *
             r +
         1);
  }
  for (int i = 0; i < 2; i++) {
    double u = (.5 * std::erfc(-x / std::sqrt(2.)) - t) /
               std::max(norm_pdf(x), 1e-300);
    x -= u / (1 + .5 * x * u);
  }
  return p > .5 ? -x : x;
}
struct SdeStrongResult {
  double euler_strong_err, milstein_strong_err, ratio;
};
inline SdeStrongResult compare_em_vs_milstein_gbm(double x, double mu,
                                                  double sigma, double T,
                                                  size_t steps, size_t paths,
                                                  uint64_t seed = 0x16C0DE) {
  if (!steps || !paths || !(T >= 0))
    throw std::invalid_argument("GBM inputs");
  mod13::SplitMix64 rng(seed);
  double dt = T / steps, a = 0, b = 0;
  for (size_t i = 0; i < paths; i++) {
    double u = x, v = x, w = 0;
    for (size_t j = 0; j < steps; j++) {
      double z = std::sqrt(dt) * rng.normal01();
      w += z;
      u += mu * u * dt + sigma * u * z;
      v += mu * v * dt + sigma * v * z + .5 * sigma * sigma * v * (z * z - dt);
    }
    double ref = x * std::exp((mu - .5 * sigma * sigma) * T + sigma * w);
    a += std::abs(u - ref);
    b += std::abs(v - ref);
  }
  return {a / paths, b / paths, a / std::max(b, 1e-30)};
}
struct VarianceReductionResult {
  double crude_est, antithetic_est, control_est, crude_var, control_var,
      reduction_factor, exact_val;
};
inline VarianceReductionResult
compare_variance_reduction(size_t n, uint64_t seed = 0x51A7E16) {
  if (n < 2)
    throw std::invalid_argument("samples");
  mod13::SplitMix64 rng(seed);
  double f = 0, g = 0, a = 0, v = 0, w = 0, c = 0;
  for (size_t i = 1; i <= n; i++) {
    double x = rng.uniform01(), y = std::exp(x), dx = x - g, dy = y - f;
    g += dx / i;
    f += dy / i;
    v += dy * (y - f);
    w += dx * (x - g);
    c += dx * (y - f);
    a += .5 * (y + std::exp(1 - x));
  }
  double beta = c / std::max(w, 1e-30), cv = std::max(0., v - beta * c);
  return {f,
          a / n,
          f - beta * (g - .5),
          v / (n - 1),
          cv / (n - 1),
          v / std::max(cv, 1e-30),
          std::exp(1.) - 1};
}
} // namespace mtb::math::mod16
