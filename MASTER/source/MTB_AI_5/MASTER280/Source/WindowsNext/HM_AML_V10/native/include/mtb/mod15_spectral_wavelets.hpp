// SPDX-License-Identifier: Apache-2.0
// MTBStudioX V10. Adapted review implementation from supplied module 15.
#pragma once
#include "mtb/core/scalar_traits.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <stdexcept>
#include <vector>
namespace mtb::math::mod15 {
using core::ScalarTraits;
using std::size_t;
template <class S> struct Complex {
  S re{}, im{};
  constexpr Complex() = default;
  constexpr Complex(S r, S i = S(0)) : re(r), im(i) {}
  Complex operator+(Complex z) const { return {re + z.re, im + z.im}; }
  Complex operator-(Complex z) const { return {re - z.re, im - z.im}; }
  Complex operator*(Complex z) const {
    return {re * z.re - im * z.im, re * z.im + im * z.re};
  }
};
template <class S> Complex<S> phase(S a) {
  S s, c;
  ScalarTraits<S>::sincos(a, s, c);
  return {c, s};
}
template <class S>
void fft_radix2(std::vector<Complex<S>> &a, bool inverse = false) {
  size_t n = a.size();
  if (!std::has_single_bit(n))
    throw std::invalid_argument("FFT length");
  for (size_t i = 1, j = 0; i < n; i++) {
    size_t b = n / 2;
    for (; j & b; b >>= 1)
      j ^= b;
    j ^= b;
    if (i < j)
      std::swap(a[i], a[j]);
  }
  for (size_t h = 1; h < n; h *= 2) {
    S ang = S(inverse ? 1 : -1) * ScalarTraits<S>::pi() / S(double(h));
    for (size_t j = 0; j < h; j++) {
      auto w = phase(ang * S(double(j)));
      for (size_t i = j; i < n; i += 2 * h) {
        auto u = a[i], v = a[i + h] * w;
        a[i] = u + v;
        a[i + h] = u - v;
      }
    }
  }
  if (inverse)
    for (auto &z : a) {
      z.re = z.re / S(double(n));
      z.im = z.im / S(double(n));
    }
}
template <class S> auto dft_direct(const std::vector<Complex<S>> &x) {
  size_t n = x.size();
  std::vector<Complex<S>> y(n);
  for (size_t k = 0; k < n; k++)
    for (size_t j = 0; j < n; j++)
      y[k] = y[k] + x[j] * phase(S(-2) * ScalarTraits<S>::pi() / S(double(n)) *
                                 S(double(k * j)));
  return y;
}
// Legacy db4 function names refer to the four-tap D4 (db2).
template <class S> void db4_coeffs(S *h, S *g) {
  using T = ScalarTraits<S>;
  S s = T::sqrt(S(3)), d = S(4) * T::sqrt(S(2));
  h[0] = (S(1) + s) / d;
  h[1] = (S(3) + s) / d;
  h[2] = (S(3) - s) / d;
  h[3] = (S(1) - s) / d;
  for (int i = 0; i < 4; i++)
    g[i] = i % 2 ? -h[3 - i] : h[3 - i];
}
template<class S,class Buffer>
inline void haar_into(const Buffer& x,Buffer& y,bool inverse,const S* h,const S* g){
    const auto n=x.size();
    for(size_t i=0;i<n/2;++i){
      const auto l=i+n/2,k=2*i;
      if(inverse){
        y[k]=S(0)+h[0]*x[i]+g[0]*x[l];
        y[k+1]=S(0)+h[1]*x[i]+g[1]*x[l];
      }else{
        y[i]=S(0)+h[0]*x[k]+h[1]*x[k+1];
        y[l]=S(0)+g[0]*x[k]+g[1]*x[k+1];
      }
    }
}
template<class S,std::size_t N>
inline auto haar_fixed(const std::array<S,N>& x,bool inverse){
    static_assert(N>0 && N%2==0);
    const S c=S(1)/ScalarTraits<S>::sqrt(S(2));
    const S h[]={c,c},g[]={c,-c};
    std::array<S,N> y{};
    haar_into(x,y,inverse,h,g);
    return y;
}
template<class S,std::size_t N> auto dwt_haar_forward(const std::array<S,N>& x){return haar_fixed(x,false);}
template<class S,std::size_t N> auto dwt_haar_inverse(const std::array<S,N>& x){return haar_fixed(x,true);}
template <class S> auto wave(const std::vector<S> &x, bool inverse, bool haar) {
  size_t n = x.size();
  if (!n || n % 2)
    throw std::invalid_argument("even length required");
  S h[4], g[4];
  if (haar) {
    h[0] = h[1] = g[0] = S(1) / ScalarTraits<S>::sqrt(S(2));
    g[1] = -h[0];
  } else
    db4_coeffs(h, g);
  std::vector<S> y(n, S(0));
  if(haar){
    haar_into(x,y,inverse,h,g);
    return y;
  }
  for (size_t i = 0; i < n / 2; i++)
    for (int j = 0; j < 4; j++) {
      size_t k = (2 * i + j) % n, l = i + n / 2;
      if (inverse)
        y[k] = y[k] + h[j] * x[i] + g[j] * x[l];
      else {
        y[i] = y[i] + h[j] * x[k];
        y[l] = y[l] + g[j] * x[k];
      }
    }
  return y;
}
template <class S> auto dwt_haar_forward(const std::vector<S> &x) {
  return wave(x, false, true);
}
template <class S> auto dwt_haar_inverse(const std::vector<S> &x) {
  return wave(x, true, true);
}
template <class S> auto dwt_db4_forward(const std::vector<S> &x) {
  return wave(x, false, false);
}
template <class S> auto dwt_db4_inverse(const std::vector<S> &x) {
  return wave(x, true, false);
}
template <class S> auto cosine_transform(const std::vector<S> &x, bool inv) {
  using T = ScalarTraits<S>;
  size_t n = x.size();
  std::vector<S> y(n, S(0));
  for (size_t k = 0; k < n; k++) {
    S scale = T::sqrt(S(k ? 2 : 1) / S(double(n)));
    for (size_t j = 0; j < n; j++) {
      S v = scale * T::cos(T::pi() * S(double(k)) * S(j + .5) / S(double(n)));
      auto i = inv ? j : k;
      y[i] = y[i] + v * x[inv ? k : j];
    }
  }
  return y;
}
template <class S> auto dct2_forward(const std::vector<S> &x) {
  return cosine_transform(x, false);
}
template <class S> auto dct2_inverse(const std::vector<S> &x) {
  return cosine_transform(x, true);
}
template <class S>
void chebyshev_diff_matrix(size_t n, std::vector<S> &x, std::vector<S> &d) {
  using T = ScalarTraits<S>;
  size_t m = n + 1;
  if (!n || !m || m > d.max_size() / m || &x == &d)
    throw std::invalid_argument("degree");
  x.resize(m);
  d.assign(m * m, S(0));
  auto c = [=](size_t i) { return S(i == 0 || i == n ? 2 : 1); };
  for (size_t i = 0; i < m; i++)
    x[i] = T::cos(T::pi() * S(double(i)) / S(double(n)));
  for (size_t i = 0; i < m; i++)
    for (size_t j = 0; j < m; j++)
      if (i != j) {
        auto v = c(i) / c(j) * S((i + j) % 2 ? -1 : 1) / (x[i] - x[j]);
        d[i * m + j] = v;
        d[i * m + i] = d[i * m + i] - v;
      }
}
} // namespace mtb::math::mod15
