#pragma once
// MTB Hybrid Intelligence, Patch 40: precise maths (double-double, ~32 digits).
// Same algorithms as PART 3 of mtbbuild_cyp_protect.txt v2 (Dekker/Knuth
// error-free transforms, Bailey QD). Measured worst relative error against
// 60-digit mpmath: add/mul/div ~2e-32, sqrt ~9e-32, exp/log ~4e-30.
// Real-number maths is never exactly "error free"; this gives a tested bound.
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cfloat>
#include <limits>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
#error "mtbx precise_math: do not build with -ffast-math or /fp:fast"
#endif
#if defined(FLT_EVAL_METHOD) && FLT_EVAL_METHOD != 0
#error "mtbx precise_math: needs plain 64-bit double maths (x64 / SSE2), not x87"
#endif

namespace mtbx::hi::precise {

struct DD {
    double hi = 0.0, lo = 0.0;
    constexpr DD() = default;
    constexpr DD(double h) : hi(h), lo(0.0) {}  // NOLINT: implicit on purpose
    constexpr DD(double h, double l) : hi(h), lo(l) {}
};

// Error-free transforms in their normal finite range. Extreme products and
// reductions use the H2.4 exact binary accumulator below.
[[nodiscard]] inline DD two_sum(double a, double b) noexcept {
    const double s = a + b, bb = s - a;
    return {s, (a - (s - bb)) + (b - bb)};
}
[[nodiscard]] inline DD quick_two_sum(double a, double b) noexcept {  // needs |a| >= |b|
    const double s = a + b;
    return {s, b - (s - a)};
}
[[nodiscard]] inline DD two_prod(double a, double b) noexcept {
    const double p = a * b;
    return {p, std::fma(a, b, -p)};
}

namespace detail {
[[nodiscard]] inline DD exact_add(DD a, DD b) noexcept;
[[nodiscard]] inline DD exact_mul(DD a, DD b) noexcept;
}

[[nodiscard]] inline DD operator+(DD a, DD b) noexcept {
    DD s = two_sum(a.hi, b.hi);
    if (!std::isfinite(s.hi)) return detail::exact_add(a, b);
    const DD t = two_sum(a.lo, b.lo);
    s.lo += t.hi;
    s = quick_two_sum(s.hi, s.lo);
    s.lo += t.lo;
    return quick_two_sum(s.hi, s.lo);
}
[[nodiscard]] inline DD operator-(DD a) noexcept { return {-a.hi, -a.lo}; }
[[nodiscard]] inline DD operator-(DD a, DD b) noexcept { return a + (-b); }
[[nodiscard]] inline DD operator*(DD a, DD b) noexcept {
    const double hi = a.hi * b.hi;
    if (a.hi == 0.0 || b.hi == 0.0) return DD(hi);
    // Ordinary products retain the inexpensive FMA/error-free path.
    // A generous margin keeps residuals away from binary64 range limits.
    if (!(std::fabs(hi) >= 0x1p-900 && std::fabs(hi) <= 0x1p900))
        return detail::exact_mul(a, b);
    DD p{hi, std::fma(a.hi, b.hi, -hi)};
    p.lo += a.hi * b.lo + a.lo * b.hi;
    return quick_two_sum(p.hi, p.lo);
}
[[nodiscard]] inline bool operator<(DD a, DD b) noexcept { return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo); }
[[nodiscard]] inline bool operator==(DD a, DD b) noexcept { return a.hi == b.hi && a.lo == b.lo; }
[[nodiscard]] inline DD dd_abs(DD a) noexcept { return a.hi < 0.0 ? -a : a; }
[[nodiscard]] inline DD dd_ldexp(DD a, int e) noexcept { return {std::ldexp(a.hi, e), std::ldexp(a.lo, e)}; }

namespace detail {
// Shared positive binary scaling for division, power and H2.1 exp.
// Callers supply a mantissa close to unity. Exponential callers already
// enforce the analytical overflow cutoff and may clamp rounding overshoot.
[[nodiscard]] inline DD scale_positive(DD value, int exponent, bool clamp_high = false) noexcept {
    constexpr double maxv = std::numeric_limits<double>::max();
    if (value.hi == 0.0) return {};
    if (exponent > 1026) return DD(clamp_high ? maxv : HUGE_VAL);
    if (exponent >= 1023) {
        const DD limit(std::ldexp(maxv, -exponent));
        if (limit < value) return DD(clamp_high ? maxv : HUGE_VAL);
    }
    if (exponent < -1076) return {};
    if (exponent <= -1021) {
        const DD units = dd_ldexp(value, exponent + 1074);
        if (units < DD(0x1p52)) {
            double n = std::floor(units.hi);
            DD fraction = units - DD(n);
            if (fraction < DD(0.0)) {
                --n;
                fraction = fraction + DD(1.0);
            }
            if (DD(0.5) < fraction ||
                (fraction == DD(0.5) && std::fmod(n, 2.0) != 0.0)) ++n;
            return DD(std::ldexp(n, -1074));
        }
    }
    DD result = dd_ldexp(value, exponent);
    if (result.hi == maxv && result.lo > 0.0) result.lo = 0.0;
    return result;
}

// Fused first residual, followed by one double-double correction.
// The input range is restricted by operator/ so the products cannot overflow
// or silently lose the residual into the binary64 subnormal region.
[[nodiscard]] inline DD divide_core(DD a, DD b) noexcept {
    const double q = a.hi / b.hi;
    const DD r = two_sum(std::fma(-q, b.hi, a.hi), a.lo) - two_prod(q, b.lo);
    return quick_two_sum(q, r.hi / b.hi);
}
} // namespace detail

[[nodiscard]] inline DD operator/(DD a, DD b) noexcept {
    const double aa = std::fabs(a.hi), bb = std::fabs(b.hi);
    if (aa >= 0x1p-450 && aa <= 0x1p450 && bb >= 0x1p-450 && bb <= 0x1p450)
        return detail::divide_core(a, b);
    if (!std::isfinite(aa) || !std::isfinite(bb) || aa == 0.0 || bb == 0.0)
        return DD(a.hi / b.hi);
    const bool neg = std::signbit(a.hi) != std::signbit(b.hi);
    int ea = 0, eb = 0;
    (void)std::frexp(aa, &ea);
    (void)std::frexp(bb, &eb);
    const DD m = detail::divide_core(dd_ldexp(dd_abs(a), -ea), dd_ldexp(dd_abs(b), -eb));
    const DD result = detail::scale_positive(m, ea - eb);
    return neg ? -result : result;
}
inline DD& operator+=(DD& a, DD b) noexcept { return a = a + b; }
inline DD& operator-=(DD& a, DD b) noexcept { return a = a - b; }
inline DD& operator*=(DD& a, DD b) noexcept { return a = a * b; }
inline DD& operator/=(DD& a, DD b) noexcept { return a = a / b; }

inline constexpr DD kPi   {3.141592653589793,  1.2246467991473532e-16};
inline constexpr DD kE    {2.718281828459045,  1.4456468917292502e-16};
inline constexpr DD kLn2  {0.6931471805599453, 2.3190468138462996e-17};
inline constexpr DD kSqrt2{1.4142135623730951,-9.667293313452913e-17};
inline constexpr double kDDEps = 4.93038065763132e-32;  // 2^-104

namespace detail {
// Exact rational 1/n split into two nearest binary64 limbs offline. One
// immutable table shared by exp/log and expm1/log1p, replacing repeated
// corrected divisions in their convergent series. No training weights.
inline constexpr std::array<DD, 80> reciprocal_int{{
    DD{0x0.0p+0, 0x0.0p+0},
    DD{0x1.0000000000000p+0, 0x0.0p+0},
    DD{0x1.0000000000000p-1, 0x0.0p+0},
    DD{0x1.5555555555555p-2, 0x1.5555555555555p-56},
    DD{0x1.0000000000000p-2, 0x0.0p+0},
    DD{0x1.999999999999ap-3, -0x1.999999999999ap-57},
    DD{0x1.5555555555555p-3, 0x1.5555555555555p-57},
    DD{0x1.2492492492492p-3, 0x1.2492492492492p-57},
    DD{0x1.0000000000000p-3, 0x0.0p+0},
    DD{0x1.c71c71c71c71cp-4, 0x1.c71c71c71c71cp-58},
    DD{0x1.999999999999ap-4, -0x1.999999999999ap-58},
    DD{0x1.745d1745d1746p-4, -0x1.745d1745d1746p-59},
    DD{0x1.5555555555555p-4, 0x1.5555555555555p-58},
    DD{0x1.3b13b13b13b14p-4, -0x1.3b13b13b13b14p-58},
    DD{0x1.2492492492492p-4, 0x1.2492492492492p-58},
    DD{0x1.1111111111111p-4, 0x1.1111111111111p-60},
    DD{0x1.0000000000000p-4, 0x0.0p+0},
    DD{0x1.e1e1e1e1e1e1ep-5, 0x1.e1e1e1e1e1e1ep-61},
    DD{0x1.c71c71c71c71cp-5, 0x1.c71c71c71c71cp-59},
    DD{0x1.af286bca1af28p-5, 0x1.af286bca1af28p-59},
    DD{0x1.999999999999ap-5, -0x1.999999999999ap-59},
    DD{0x1.8618618618618p-5, 0x1.8618618618618p-59},
    DD{0x1.745d1745d1746p-5, -0x1.745d1745d1746p-60},
    DD{0x1.642c8590b2164p-5, 0x1.642c8590b2164p-60},
    DD{0x1.5555555555555p-5, 0x1.5555555555555p-59},
    DD{0x1.47ae147ae147bp-5, -0x1.eb851eb851eb8p-61},
    DD{0x1.3b13b13b13b14p-5, -0x1.3b13b13b13b14p-59},
    DD{0x1.2f684bda12f68p-5, 0x1.2f684bda12f68p-59},
    DD{0x1.2492492492492p-5, 0x1.2492492492492p-59},
    DD{0x1.1a7b9611a7b96p-5, 0x1.1a7b9611a7b96p-61},
    DD{0x1.1111111111111p-5, 0x1.1111111111111p-61},
    DD{0x1.0842108421084p-5, 0x1.0842108421084p-60},
    DD{0x1.0000000000000p-5, 0x0.0p+0},
    DD{0x1.f07c1f07c1f08p-6, -0x1.f07c1f07c1f08p-61},
    DD{0x1.e1e1e1e1e1e1ep-6, 0x1.e1e1e1e1e1e1ep-62},
    DD{0x1.d41d41d41d41dp-6, 0x1.0750750750750p-60},
    DD{0x1.c71c71c71c71cp-6, 0x1.c71c71c71c71cp-60},
    DD{0x1.bacf914c1bad0p-6, -0x1.bacf914c1bad0p-60},
    DD{0x1.af286bca1af28p-6, 0x1.af286bca1af28p-60},
    DD{0x1.a41a41a41a41ap-6, 0x1.0690690690690p-60},
    DD{0x1.999999999999ap-6, -0x1.999999999999ap-60},
    DD{0x1.8f9c18f9c18fap-6, -0x1.f3831f3831f38p-61},
    DD{0x1.8618618618618p-6, 0x1.8618618618618p-60},
    DD{0x1.7d05f417d05f4p-6, 0x1.7d05f417d05f4p-62},
    DD{0x1.745d1745d1746p-6, -0x1.745d1745d1746p-61},
    DD{0x1.6c16c16c16c17p-6, -0x1.f49f49f49f49fp-61},
    DD{0x1.642c8590b2164p-6, 0x1.642c8590b2164p-61},
    DD{0x1.5c9882b931057p-6, 0x1.310572620ae4cp-61},
    DD{0x1.5555555555555p-6, 0x1.5555555555555p-60},
    DD{0x1.4e5e0a72f0539p-6, 0x1.e0a72f0539783p-60},
    DD{0x1.47ae147ae147bp-6, -0x1.eb851eb851eb8p-62},
    DD{0x1.4141414141414p-6, 0x1.4141414141414p-62},
    DD{0x1.3b13b13b13b14p-6, -0x1.3b13b13b13b14p-60},
    DD{0x1.3521cfb2b78c1p-6, 0x1.a90e7d95bc60ap-61},
    DD{0x1.2f684bda12f68p-6, 0x1.2f684bda12f68p-60},
    DD{0x1.29e4129e4129ep-6, 0x1.04a7904a7904ap-60},
    DD{0x1.2492492492492p-6, 0x1.2492492492492p-60},
    DD{0x1.1f7047dc11f70p-6, 0x1.1f7047dc11f70p-60},
    DD{0x1.1a7b9611a7b96p-6, 0x1.1a7b9611a7b96p-62},
    DD{0x1.15b1e5f75270dp-6, 0x1.15b1e5f75270dp-64},
    DD{0x1.1111111111111p-6, 0x1.1111111111111p-62},
    DD{0x1.0c9714fbcda3bp-6, -0x1.f79b47582192ep-61},
    DD{0x1.0842108421084p-6, 0x1.0842108421084p-61},
    DD{0x1.0410410410410p-6, 0x1.0410410410410p-60},
    DD{0x1.0000000000000p-6, 0x0.0p+0},
    DD{0x1.f81f81f81f820p-7, -0x1.f81f81f81f820p-61},
    DD{0x1.f07c1f07c1f08p-7, -0x1.f07c1f07c1f08p-62},
    DD{0x1.e9131abf0b767p-7, 0x1.503d226357e17p-62},
    DD{0x1.e1e1e1e1e1e1ep-7, 0x1.e1e1e1e1e1e1ep-63},
    DD{0x1.dae6076b981dbp-7, -0x1.9f89467e251a0p-63},
    DD{0x1.d41d41d41d41dp-7, 0x1.0750750750750p-61},
    DD{0x1.cd85689039b0bp-7, -0x1.76fc64f52edf9p-62},
    DD{0x1.c71c71c71c71cp-7, 0x1.c71c71c71c71cp-61},
    DD{0x1.c0e070381c0e0p-7, 0x1.c0e070381c0e0p-61},
    DD{0x1.bacf914c1bad0p-7, -0x1.bacf914c1bad0p-61},
    DD{0x1.b4e81b4e81b4fp-7, -0x1.f92c5f92c5f93p-61},
    DD{0x1.af286bca1af28p-7, 0x1.af286bca1af28p-61},
    DD{0x1.a98ef606a63bep-7, -0x1.f959c427e5671p-61},
    DD{0x1.a41a41a41a41ap-7, 0x1.0690690690690p-61},
    DD{0x1.9ec8e951033d9p-7, 0x1.d2a2067b23a54p-63},
}};
}


// H2.1: scale positive finite square-root inputs into a safe range before
// using the existing double-double residual correction. The power-of-two
// scaling is exact except where the original low component is unrepresentable.
[[nodiscard]] inline DD dd_sqrt(DD a) noexcept {
    if (a.hi == 0.0) return {};
    if (a.hi < 0.0 || std::isnan(a.hi)) return {std::nan(""), 0.0};
    if (std::isinf(a.hi)) return a;
    int e = 0;
    (void)std::frexp(a.hi, &e);
    if (e % 2 != 0) --e;
    const DD m = dd_ldexp(a, -e);
    const double x = std::sqrt(m.hi);
    const DD diff = m - two_prod(x, x);
    return dd_ldexp(two_sum(x, diff.hi / (2.0 * x)), e / 2);
}

namespace detail {
// Split constants: log(DBL_MAX), log(denorm_min / 2). Computed at 100
// decimal digits. The finite exponential domain is bounded by DBL_MAX.
inline constexpr DD kExpMaxLog{709.782712893384, 2.3636017071323592e-14};
inline constexpr DD kExpZeroLog{-745.1332191019412, 1.4483164125345337e-14};

// Reuse the same nearest-even subnormal scaling for all algorithms.
[[nodiscard]] inline DD scale_exp(DD value, int exponent) noexcept {
    return scale_positive(value, exponent, true);
}
}  // namespace detail

[[nodiscard]] inline DD dd_exp(DD a) noexcept {
    if (std::isnan(a.hi)) return a;
    if (detail::kExpMaxLog < a) return {HUGE_VAL, 0.0};
    if (a < detail::kExpZeroLog || a == detail::kExpZeroLog) return {};
    if (a.hi == 0.0 && a.lo == 0.0) return {1.0};
    const double m = std::floor(a.hi / kLn2.hi + 0.5);
    DD r = dd_ldexp(a - kLn2 * DD(m), -9);      // |r| <= ln2/1024
    DD s{}, term = r;                          // existing reduced exp(r)-1
    for (int n = 2; n < 30; ++n) {
        s += term;
        term = (term * r) * detail::reciprocal_int[static_cast<std::size_t>(n)];
        if (std::fabs(term.hi) <= 1e-36 * std::fabs(s.hi)) break;
    }
    for (int i = 0; i < 9; ++i) s = dd_ldexp(s, 1) + s * s;
    return detail::scale_exp(s + DD(1.0), static_cast<int>(m));
}

// H2.1: reduce to a mantissa near 1. The atanh series is evaluated as
// 2 * z * (1 + z^2/3 + ...); |z| <= 0.172. Factoring out z retains
// relative accuracy for log(1+tiny), and avoids exp(-log(a)) overflow.
[[nodiscard]] inline DD dd_log(DD a) noexcept {
    if (a.hi == 1.0 && std::fabs(a.lo) < 1e-32) {
        // The quadratic correction is below DD resolution; avoid scaling
        // away a very small (possibly subnormal) low component.
        return DD(a.lo);
    }
    // Preserve Patch 40's public domain behavior: log(0) is NaN.
    if (a.hi <= 0.0 || std::isnan(a.hi)) return {std::nan(""), 0.0};
    if (std::isinf(a.hi)) return a;
    int e = 0;
    (void)std::frexp(a.hi, &e);
    DD m = dd_ldexp(a, -e);
    if (m.hi < 0.7071067811865476) {
        m = dd_ldexp(m, 1);
        --e;
    }
    const DD z = (m - DD(1.0)) / (m + DD(1.0));
    const DD z2 = z * z;
    DD sum(1.0), term(1.0);
    for (int k = 1; k <= 25; ++k) {
        term *= z2;
        const DD add = term * detail::reciprocal_int[static_cast<std::size_t>(2 * k + 1)];
        sum += add;
        if (std::fabs(add.hi) < 1e-35) break;
    }
    return dd_ldexp(z * sum, 1) + kLn2 * DD(static_cast<double>(e));
}

namespace detail {
[[nodiscard]] inline DD pow_log(DD l, DD e) noexcept {
    if (l.hi == 0.0 || e.hi == 0.0) return DD(1.0);
    if (std::isinf(l.hi) || std::isinf(e.hi) ||
        std::fabs(e.hi) > 1000.0 / std::fabs(l.hi)) {
        return DD(std::signbit(l.hi) == std::signbit(e.hi) ? HUGE_VAL : 0.0);
    }
    return dd_exp(e * l);
}
struct ScaledDD { DD m; int exponent; };
[[nodiscard]] inline ScaledDD normalized(DD m, int e = 0) noexcept {
    int shift = 0;
    (void)std::frexp(m.hi, &shift);
    return {dd_ldexp(m, -shift), e + shift};
}
[[nodiscard]] inline ScaledDD mul_scaled(ScaledDD a, ScaledDD b) noexcept {
    return normalized(a.m * b.m, a.exponent + b.exponent);
}
[[nodiscard]] inline DD pow_small(DD base, unsigned long long k, bool inverse) noexcept {
    DD r(1.0);
    // Start at the first set bit instead of multiplying by identity.
    if (k) {
        while ((k & 1ULL) == 0ULL) { base *= base; k >>= 1; }
        r = base;
        while ((k >>= 1) != 0ULL) {
            base *= base;
            if (k & 1ULL) r *= base;
        }
    }
    return inverse ? DD(1.0) / r : r;
}
} // namespace detail

[[nodiscard]] inline DD dd_pow(DD base, long long n) noexcept {
    const bool inverse = n < 0;
    unsigned long long k = inverse ? 0ULL - static_cast<unsigned long long>(n) : static_cast<unsigned long long>(n);
    if (k == 0) return DD(1.0);
    // Hot path: typical small integer powers of safely bounded finite bases
    // need neither exponent extraction nor range-managed multiplication.
    if (k <= 32ULL && ((base.hi >= 0x1p-8 && base.hi <= 0x1p8) ||
                       (base.hi <= -0x1p-8 && base.hi >= -0x1p8)))
        return detail::pow_small(base, k, inverse);
    if (std::isnan(base.hi)) return DD(std::nan(""));
    const bool neg = std::signbit(base.hi) && (k & 1ULL);
    if (base.hi == 0.0 || std::isinf(base.hi)) {
        const double r = (base.hi == 0.0) != inverse ? 0.0 : HUGE_VAL;
        return DD(neg ? -r : r);
    }
    if (n == 1) return base;
    if (n == -1) return DD(1.0) / base;
    base = dd_abs(base);
    DD r{};
    if (k > 4096ULL) {
        // Exact unsigned 64-bit integer exponent in two limbs, including
        // |LLONG_MIN|. Avoid accumulation of per-multiply rounding error
        // for enormous powers of bases close to one.
        const DD exponent = DD(static_cast<double>(k >> 32U) * 0x1p32) +
                            DD(static_cast<double>(k & 0xffffffffULL));
        r = detail::pow_log(dd_log(base), inverse ? -exponent : exponent);
    } else {
        int e = 0;
        (void)std::frexp(base.hi, &e);
        // Ordinary powers keep the fast original exponentiation path when
        // a conservative exponent bound excludes intermediate range loss.
        if (static_cast<unsigned long long>(std::abs(e) + 1) * k < 450ULL) {
            r = detail::pow_small(base, k, inverse);
        } else {
            auto factor = detail::normalized(base);
            if (inverse) factor = detail::normalized(DD(1.0) / factor.m, -factor.exponent);
            auto acc = detail::normalized(DD(1.0));
            while (k) {
                if (k & 1ULL) acc = detail::mul_scaled(acc, factor);
                k >>= 1;
                if (k) factor = detail::mul_scaled(factor, factor);
            }
            r = detail::scale_positive(acc.m, acc.exponent);
        }
    }
    return neg ? -r : r;
}
[[nodiscard]] inline DD dd_pow(DD base, DD e) noexcept {
    if (std::isnan(base.hi) || std::isnan(e.hi) || base.hi < 0.0) return DD(std::nan(""));
    if (e.hi == 0.0) return DD(1.0);
    if (base.hi == 0.0) return DD(e.hi < 0.0 ? HUGE_VAL : 0.0);
    return detail::pow_log(dd_log(base), e);
}

// Sums. Plain double sums can lose ALL digits (1e16 + 1 - 1e16 == 0).
struct NeumaierAccumulator {
    double sum=0, correction=0;
    void add(double x) noexcept {
        const double t=sum+x;
        correction+=std::fabs(sum)>=std::fabs(x)?(sum-t)+x:(x-t)+sum;
        sum=t;
    }
    double value() const noexcept {return sum+correction;}
};
[[nodiscard]] inline double sum_neumaier(std::span<const double> v) noexcept {
    NeumaierAccumulator a;
    for(double x:v)a.add(x);
    return a.value();
}
namespace detail {
// H2.4 exact accumulation of finite binary64 sums/products. Every finite
// product is an integer multiple of 2^-2148. 68 x 64 bits covers the
// largest product (<2^2048) plus >=64 carry bits for a size_t-sized span.
// Separate unsigned positive/negative bins avoid signed-overflow UB.
// One shared accumulator serves extreme multiplication, addition, sum and dot.
struct BinaryAccumulator {
    static constexpr int origin = -2148;
    static constexpr std::size_t words = 68;
    static_assert(sizeof(std::size_t) <= 8);
    using Limbs = std::array<std::uint64_t, words>;
    Limbs pos{}, neg{};
    bool nan = false, pinf = false, ninf = false;
    struct Part { std::uint64_t sig; int exp; bool negative; };
    [[nodiscard]] static Part split(double x) noexcept {
        const auto u = std::bit_cast<std::uint64_t>(x);
        const int e = static_cast<int>((u >> 52U) & 0x7ffU);
        const auto f = u & 0xfffffffffffffULL;
        return {e == 0 ? f : (f | (1ULL << 52U)), e == 0 ? -1074 : e - 1075, (u >> 63U) != 0};
    }
    static void add_word(Limbs& dst, std::size_t i, std::uint64_t x) noexcept {
        while (x && i < words) {
            const auto old = dst[i];
            dst[i] += x;
            x = dst[i] < old ? 1U : 0U;
            ++i;
        }
    }
    static void insert(Limbs& dst, std::uint64_t value, int bit) noexcept {
        if (!value) return;
        const auto index = static_cast<std::size_t>(bit / 64);
        const auto shift = static_cast<unsigned>(bit % 64);
        add_word(dst, index, value << shift);
        if (shift) add_word(dst, index + 1U, value >> (64U - shift));
    }
    void special(double x) noexcept {
        if (std::isnan(x)) nan = true;
        else if (std::signbit(x)) ninf = true;
        else pinf = true;
    }
    void add(double x) noexcept {
        if (!std::isfinite(x)) { special(x); return; }
        const auto a = split(x);
        insert(a.negative ? neg : pos, a.sig, a.exp - origin);
    }
    void product(double x, double y) noexcept {
        if (!std::isfinite(x) || !std::isfinite(y)) { special(x * y); return; }
        const auto a = split(x), b = split(y);
        if (!a.sig || !b.sig) return;
        auto& dst = a.negative != b.negative ? neg : pos;
        const int bit = a.exp + b.exp - origin;
        // Portable 53 x 53 bit multiplication using 32-bit limbs; no
        // compiler-specific 128-bit integer or floating intermediate.
        constexpr std::uint64_t mask = 0xffffffffULL;
        const auto al = a.sig & mask, ah = a.sig >> 32U;
        const auto bl = b.sig & mask, bh = b.sig >> 32U;
        const auto low = al * bl;
        const auto middle = ah * bl + al * bh + (low >> 32U);
        const auto hi = ah * bh + (middle >> 32U);
        insert(dst, (low & mask) | (middle << 32U), bit);
        insert(dst, hi, bit + 64);
    }
    [[nodiscard]] static int compare(const Limbs& a, const Limbs& b) noexcept {
        for (std::size_t i = words; i-- > 0;) {
            if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
        }
        return 0;
    }
    [[nodiscard]] static Limbs subtract(const Limbs& a, const Limbs& b) noexcept {
        Limbs r{};
        std::uint64_t borrow = 0;
        for (std::size_t i = 0; i < words; ++i) {
            const auto t = a[i] - b[i];
            r[i] = t - borrow;
            borrow = (a[i] < b[i] || t < borrow) ? 1U : 0U;
        }
        return r;
    }
    [[nodiscard]] static int top_bit(const Limbs& a) noexcept {
        for (std::size_t i = words; i-- > 0;) {
            if (a[i]) return static_cast<int>(i * 64U) + 63 - std::countl_zero(a[i]);
        }
        return -1;
    }
    [[nodiscard]] static bool bit_set(const Limbs& a, int n) noexcept {
        if (n < 0) return false;
        return ((a[static_cast<std::size_t>(n / 64)] >> static_cast<unsigned>(n % 64)) & 1U) != 0;
    }
    [[nodiscard]] static bool lower_bits(const Limbs& a, int n) noexcept {
        if (n <= 0) return false;
        const auto i = static_cast<std::size_t>(n / 64);
        for (std::size_t j = 0; j < i; ++j) if (a[j]) return true;
        const auto shift = static_cast<unsigned>(n % 64);
        return shift && (a[i] & ((1ULL << shift) - 1U)) != 0;
    }
    struct Rounded { std::uint64_t sig; int shift; };
    [[nodiscard]] static Rounded rounded(const Limbs& a) noexcept {
        const int top = top_bit(a);
        if (top < 0) return {0, 0};
        const int cut = std::max(top - 52, -1074 - origin);
        std::uint64_t sig = 0;
        if (top >= cut) {
            const auto i = static_cast<std::size_t>(cut / 64);
            const auto shift = static_cast<unsigned>(cut % 64);
            sig = a[i] >> shift;
            if (shift && i + 1U < words) sig |= a[i + 1U] << (64U - shift);
        }
        if (bit_set(a, cut - 1) && (lower_bits(a, cut - 1) || (sig & 1U))) ++sig;
        return {sig, cut};
    }
    [[nodiscard]] static double as_double(Rounded r) noexcept {
        return std::ldexp(static_cast<double>(r.sig), r.shift + origin);
    }
    [[nodiscard]] DD result() const noexcept {
        if (nan || (pinf && ninf)) return DD(std::nan(""));
        if (pinf || ninf) return DD(ninf ? -HUGE_VAL : HUGE_VAL);
        const int cmp = compare(pos, neg);
        if (!cmp) return {};
        const bool negative = cmp < 0;
        const auto magnitude = negative ? subtract(neg, pos) : subtract(pos, neg);
        // The existing library's strict finite limit is DBL_MAX.
        constexpr int max_bit = 1023 - origin;
        const int top = top_bit(magnitude);
        if (top >= max_bit) {
            Limbs limit{};
            insert(limit, (1ULL << 53U) - 1U, max_bit - 52);
            if (compare(magnitude, limit) > 0) return DD(negative ? -HUGE_VAL : HUGE_VAL);
        }
        const auto h = rounded(magnitude);
        if (!h.sig) return DD(negative ? -0.0 : 0.0);
        Limbs high{};
        insert(high, h.sig, h.shift);
        const int rc = compare(magnitude, high);
        const auto remainder = rc < 0 ? subtract(high, magnitude) : subtract(magnitude, high);
        const double lo = as_double(rounded(remainder));
        const DD r{as_double(h), rc < 0 ? -lo : lo};
        return negative ? -r : r;
    }
};
[[nodiscard]] inline DD exact_add(DD a, DD b) noexcept {
    BinaryAccumulator s;
    s.add(a.hi); s.add(a.lo); s.add(b.hi); s.add(b.lo);
    return s.result();
}
[[nodiscard]] inline DD exact_mul(DD a, DD b) noexcept {
    if (!std::isfinite(a.hi) || !std::isfinite(b.hi) || a.hi == 0.0 || b.hi == 0.0)
        return DD(a.hi * b.hi);
    BinaryAccumulator s;
    s.product(a.hi,b.hi); s.product(a.hi,b.lo);
    s.product(a.lo,b.hi); s.product(a.lo,b.lo);
    return s.result();
}
} // namespace detail
[[nodiscard]] inline DD sum_dd(std::span<const double> v) noexcept {
    detail::BinaryAccumulator s;
    for (const double x : v) s.add(x);
    return s.result();
}
[[nodiscard]] inline DD dot_dd(std::span<const double> a, std::span<const double> b) noexcept {
    detail::BinaryAccumulator s;
    const std::size_t n = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i) s.product(a[i], b[i]);
    return s.result();
}

// H2.3: accurate near-zero exponential and logarithm, overflow-safe lengths.
// They extend the existing DD functions (no second arithmetic runtime).

// exp(x) - 1 keeping full relative accuracy for tiny |x|, where
// dd_exp(x) - 1 would cancel away most digits.
[[nodiscard]] inline DD dd_expm1(DD x) noexcept {
    if (std::isnan(x.hi)) return x;
    if (x.hi == 0.0 && x.lo == 0.0) return x;
    if (std::fabs(x.hi) <= 0x1p-108) return x;
    if (std::fabs(x.hi) >= 0.5) {
        const DD v = dd_exp(x);
        return std::isinf(v.hi) ? v : v - DD(1.0);
    }
    DD s{}, term = x;  // Taylor series x + x^2/2! + ...
    for (int n = 2; n < 64; ++n) {
        s += term;
        term = (term * x) * detail::reciprocal_int[static_cast<std::size_t>(n)];
        if (std::fabs(term.hi) <= 1e-35 * std::fabs(s.hi)) break;
    }
    return s;
}

// log(1 + x) keeping full relative accuracy for tiny |x|. Follows Patch 40's
// log domain convention: x <= -1 gives NaN (log(0) is NaN in this library).
[[nodiscard]] inline DD dd_log1p(DD x) noexcept {
    if (std::isnan(x.hi)) return x;
    if (x.hi == 0.0 && x.lo == 0.0) return x;
    if (x < DD(-1.0) || x == DD(-1.0)) return {std::nan(""), 0.0};
    if (std::isinf(x.hi)) return x;
    if (std::fabs(x.hi) <= 0x1p-108) return x;
    if (std::fabs(x.hi) >= 0.25) return dd_log(DD(1.0) + x);
    // log1p(x) = 2 atanh(z), z = x / (2 + x), |z| < 0.143
    const DD z = x / (DD(2.0) + x);
    const DD z2 = z * z;
    DD sum = 1.0, p = 1.0;
    for (int k = 1; k < 40; ++k) {
        p *= z2;
        const DD t = p * detail::reciprocal_int[static_cast<std::size_t>(2 * k + 1)];
        sum += t;
        if (std::fabs(t.hi) <= 1e-35) break;
    }
    return dd_ldexp(z * sum, 1);
}

// sqrt(a^2 + b^2) without overflow or underflow of the squares.
[[nodiscard]] inline DD dd_hypot(DD a, DD b) noexcept {
    if (std::isinf(a.hi) || std::isinf(b.hi)) return {HUGE_VAL, 0.0};
    if (std::isnan(a.hi) || std::isnan(b.hi)) return {std::nan(""), 0.0};
    const DD A = dd_abs(a), B = dd_abs(b);
    const DD big = A < B ? B : A;
    if (big.hi == 0.0) return {};
    int e = 0;
    (void)std::frexp(big.hi, &e);
    const DD as = dd_ldexp(A, -e), bs = dd_ldexp(B, -e);
    return detail::scale_positive(dd_sqrt(as * as + bs * bs), e);
}

// Euclidean norm of a vector, scaled so no square overflows or underflows,
// accumulated with exact products in double-double.
[[nodiscard]] inline DD dd_norm2(std::span<const double> v) noexcept {
    double big = 0.0;
    bool nan = false;
    for (const double x : v) {
        if (std::isinf(x)) return {HUGE_VAL, 0.0};
        if (std::isnan(x)) nan = true;
        else big = std::max(big, std::fabs(x));
    }
    if (nan) return {std::nan(""), 0.0};
    if (big == 0.0) return {};
    int e = 0;
    (void)std::frexp(big, &e);
    DD s{};
    for (const double x : v) {
        const double xs = std::ldexp(x, -e);
        s += two_prod(xs, xs);
    }
    return detail::scale_positive(dd_sqrt(s), e);
}

namespace detail {
// Fixed-storage decimal limbs for exact conversion of two binary64 limbs.
// At most 1384 decimal digits for a finite binary64 pair, including the
// extreme combination DBL_MAX + denorm_min. No arbitrary-size allocation,
// external bignum dependency or duplicate runtime arithmetic.
struct DecimalUInt {
    static constexpr std::uint64_t radix = 1000000000ULL;
    std::array<std::uint32_t, 160> limb{};
    std::size_t size = 0;
    explicit DecimalUInt(std::uint64_t v = 0) noexcept {
        while (v) {
            limb[size++] = static_cast<std::uint32_t>(v % radix);
            v /= radix;
        }
    }
    void trim() noexcept { while (size && limb[size - 1] == 0) --size; }
    void mul(std::uint32_t n) noexcept {
        std::uint64_t carry = 0;
        for (std::size_t i = 0; i < size; ++i) {
            const std::uint64_t v = std::uint64_t(limb[i]) * n + carry;
            limb[i] = static_cast<std::uint32_t>(v % radix);
            carry = v / radix;
        }
        while (carry) {
            limb[size++] = static_cast<std::uint32_t>(carry % radix);
            carry /= radix;
        }
        trim();
    }
    void times2(int n) noexcept {
        while (n >= 29) { mul(1u << 29); n -= 29; }
        if (n) mul(1u << static_cast<unsigned>(n));
    }
    void times5(int n) noexcept {
        while (n >= 12) { mul(244140625u); n -= 12; }
        std::uint32_t x = 1u;
        while (n-- > 0) x *= 5u;
        if (x != 1u) mul(x);
    }
    [[nodiscard]] int compare(const DecimalUInt& b) const noexcept {
        if (size != b.size) return size < b.size ? -1 : 1;
        for (std::size_t i = size; i > 0; --i)
            if (limb[i - 1] != b.limb[i - 1]) return limb[i - 1] < b.limb[i - 1] ? -1 : 1;
        return 0;
    }
    void add(const DecimalUInt& b) noexcept {
        const std::size_t count = std::max(size, b.size);
        std::uint64_t carry = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint64_t v = std::uint64_t(i < size ? limb[i] : 0u) +
                                    (i < b.size ? b.limb[i] : 0u) + carry;
            limb[i] = static_cast<std::uint32_t>(v % radix);
            carry = v / radix;
        }
        size = count;
        if (carry) limb[size++] = static_cast<std::uint32_t>(carry);
    }
    void sub(const DecimalUInt& b) noexcept { // *this >= b
        std::uint64_t borrow = 0;
        for (std::size_t i = 0; i < size; ++i) {
            const std::uint64_t rhs = (i < b.size ? b.limb[i] : 0u) + borrow;
            const std::uint64_t lhs = limb[i];
            borrow = lhs < rhs ? 1u : 0u;
            limb[i] = static_cast<std::uint32_t>(lhs + borrow * radix - rhs);
        }
        trim();
    }
    [[nodiscard]] std::string digits() const {
        if (!size) return "0";
        std::string s = std::to_string(limb[size - 1]);
        for (std::size_t i = size - 1; i > 0; --i) {
            const auto part = std::to_string(limb[i - 1]);
            s.append(9u - part.size(), '0');
            s += part;
        }
        return s;
    }
};
struct Dyadic { std::uint64_t significand; int exponent; bool neg; };
[[nodiscard]] inline Dyadic dyadic(double v) noexcept {
    if (v == 0.0) return {0, 0, std::signbit(v)};
    int e = 0;
    const double m = std::frexp(std::fabs(v), &e);
    auto n = static_cast<std::uint64_t>(std::ldexp(m, 53));
    e -= 53;
    while ((n & 1u) == 0u) { n >>= 1u; ++e; }
    return {n, e, std::signbit(v)};
}
} // namespace detail

// Exact decimal output of the supplied binary64 pair, 1..34 significant
// digits; preserve Patch 40's magnitude half-up rounding and output shape.
[[nodiscard]] inline std::string dd_to_string(DD a, int digits = 32) {
    if (std::isnan(a.hi) || std::isnan(a.lo)) return "nan";
    if (std::isinf(a.hi) || std::isinf(a.lo)) {
        if (std::isinf(a.hi) && std::isinf(a.lo) && std::signbit(a.hi) != std::signbit(a.lo)) return "nan";
        return std::signbit(std::isinf(a.hi) ? a.hi : a.lo) ? "-inf" : "inf";
    }
    const auto h = detail::dyadic(a.hi), l = detail::dyadic(a.lo);
    if (!h.significand && !l.significand) return "0";
    const int e = !h.significand ? l.exponent : (!l.significand ? h.exponent : std::min(h.exponent,l.exponent));
    detail::DecimalUInt n(h.significand), m(l.significand);
    if (h.significand) n.times2(h.exponent-e);
    if (l.significand) m.times2(l.exponent-e);
    bool neg = h.neg;
    if (h.neg == l.neg) n.add(m);
    else if (n.compare(m) >= 0) n.sub(m);
    else { m.sub(n); n=m; neg=l.neg; }
    if (!n.size) return "0";
    if (e >= 0) n.times2(e);
    else n.times5(-e);
    std::string d = n.digits();
    int e10 = static_cast<int>(d.size()) - 1 + std::min(e, 0);
    const auto count = static_cast<std::size_t>(std::clamp(digits, 1, 34));
    const bool round_up = d.size() > count && d[count] >= '5';
    d.resize(count,'0');
    if (round_up) {
        std::size_t i = count;
        while (i && d[i-1] == '9') { d[--i] = '0'; }
        if (i) ++d[i-1];
        else { d[0] = '1'; ++e10; }
    }
    std::string out = neg ? "-" : "";
    out += d[0];
    if (count > 1) { out += '.'; out.append(d,1,std::string::npos); }
    char buf[16];
    std::snprintf(buf,sizeof buf,"e%+03d",e10);
    return out + buf;
}

// Relative error of `got` against `want`, in double (for tests and the AI's own checks).
[[nodiscard]] inline double dd_rel_err(DD got, DD want) noexcept {
    const DD d = got - want;
    return want.hi == 0.0 ? std::fabs(d.hi) : std::fabs(d.hi / want.hi);
}


}  // namespace mtbx::hi::precise
