#pragma once
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 01: High-Precision Numerical Analysis
//
// Algorithms:
//   - Error-Free Transformations (TwoSum, FastTwoSum, TwoProd via FMA / Dekker split)
//   - Double-Double (dd) IEEE-754 extended precision (~106-bit significand, ~31.9 digits)
//   - Neumaier & Ogita-Rump-Oishi compensated summation (Sum2) and dot product (Dot2)
//   - Exact Shewchuk-style adaptive non-overlapping floating-point expansion sum
//
// Mandatory compiler flags: -fno-fast-math -ffp-contract=off (GCC/Clang) or /fp:strict (MSVC)
// References:
//   Knuth (1997) TAOCP Vol. 2; Dekker (1971); Shewchuk (1997);
//   Hida, Li, Bailey (2001) QD library; Ogita, Rump, Oishi (2005) SISC 26(6).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <vector>

namespace mtb::math::mod01 {

struct TwoFloat {
    double s; // rounded result (high part)
    double e; // exact rounding error (low part)
};

// Knuth's TwoSum: exact sum a + b = s + e in round-to-nearest-even without branch.
// Cost: 6 FP ops. Valid for all finite IEEE-754 binary64 avoiding overflow.
[[nodiscard]] inline TwoFloat two_sum(double a, double b) noexcept {
    const double s = a + b;
    const double bb = s - a;
    const double e = (a - (s - bb)) + (b - bb);
    return {s, e};
}

// Dekker's FastTwoSum: requires |a| >= |b| (or a == 0).
// Cost: 3 FP ops.
[[nodiscard]] inline TwoFloat fast_two_sum(double a, double b) noexcept {
    const double s = a + b;
    const double e = b - (s - a);
    return {s, e};
}

// Dekker split constant for binary64: 2^27 + 1 = 134217729.0.
[[nodiscard]] inline TwoFloat split_double(double a) noexcept {
    constexpr double kSplitter = 134217729.0; // (1ULL << 27) + 1
    const double t = kSplitter * a;
    const double hi = t - (t - a);
    const double lo = a - hi;
    return {hi, lo};
}

// Exact TwoProd: a * b = p + e. Uses hardware FMA when available, else Dekker split.
[[nodiscard]] inline TwoFloat two_prod(double a, double b) noexcept {
    const double p = a * b;
#if defined(FP_FAST_FMA)
    const double e = std::fma(a, b, -p);
#else
    const auto [ah, al] = split_double(a);
    const auto [bh, bl] = split_double(b);
    const double e = ((ah * bh - p) + ah * bl + al * bh) + al * bl;
#endif
    return {p, e};
}

// Double-Double (dd): unevaluated sum hi + lo with |lo| <= 0.5 * ulp(hi).
struct dd {
    double hi = 0.0;
    double lo = 0.0;

    constexpr dd() noexcept = default;
    constexpr explicit dd(double h) noexcept : hi(h), lo(0.0) {}
    constexpr dd(double h, double l) noexcept : hi(h), lo(l) {}

    [[nodiscard]] constexpr double to_double() const noexcept { return hi + lo; }

    [[nodiscard]] static dd from_sum(double a, double b) noexcept {
        const auto t = two_sum(a, b);
        return dd(t.s, t.e);
    }

    [[nodiscard]] dd operator-() const noexcept { return dd(-hi, -lo); }

    [[nodiscard]] friend dd operator+(const dd& a, const dd& b) noexcept {
        // Accurate IEEE-style dd addition (Joldes-Muller-Popescu / QD).
        const auto s = two_sum(a.hi, b.hi);
        const auto t = two_sum(a.lo, b.lo);
        const auto c = fast_two_sum(s.s, s.e + t.s);
        const auto z = fast_two_sum(c.s, c.e + t.e);
        return dd(z.s, z.e);
    }

    [[nodiscard]] friend dd operator+(const dd& a, double b) noexcept {
        const auto s = two_sum(a.hi, b);
        const auto z = fast_two_sum(s.s, s.e + a.lo);
        return dd(z.s, z.e);
    }

    [[nodiscard]] friend dd operator-(const dd& a, const dd& b) noexcept {
        return a + (-b);
    }

    [[nodiscard]] friend dd operator-(const dd& a, double b) noexcept {
        return a + (-b);
    }

    [[nodiscard]] friend dd operator*(const dd& a, const dd& b) noexcept {
        const auto p = two_prod(a.hi, b.hi);
        const double err = p.e + (a.hi * b.lo + a.lo * b.hi);
        const auto z = fast_two_sum(p.s, err);
        return dd(z.s, z.e);
    }

    [[nodiscard]] friend dd operator*(const dd& a, double b) noexcept {
        const auto p = two_prod(a.hi, b);
        const auto z = fast_two_sum(p.s, p.e + a.lo * b);
        return dd(z.s, z.e);
    }

    [[nodiscard]] friend dd operator/(const dd& a, const dd& b) noexcept {
        const double q1 = a.hi / b.hi;
        const dd r1 = a - b * q1;
        const double q2 = r1.hi / b.hi;
        const dd r2 = r1 - b * q2;
        const double q3 = r2.hi / b.hi;
        const auto s1 = fast_two_sum(q1, q2);
        return dd(s1.s, s1.e) + dd(q3, 0.0);
    }

    [[nodiscard]] friend bool operator<(const dd& a, const dd& b) noexcept {
        return (a.hi < b.hi) || (a.hi == b.hi && a.lo < b.lo);
    }
    [[nodiscard]] friend bool operator<=(const dd& a, const dd& b) noexcept {
        return (a.hi < b.hi) || (a.hi == b.hi && a.lo <= b.lo);
    }
    [[nodiscard]] friend bool operator>(const dd& a, const dd& b) noexcept {
        return b < a;
    }
    [[nodiscard]] friend bool operator>=(const dd& a, const dd& b) noexcept {
        return !(a < b);
    }
    [[nodiscard]] friend bool operator==(const dd& a, const dd& b) noexcept {
        return (a.hi == b.hi) && (a.lo == b.lo);
    }
};

[[nodiscard]] inline dd abs(const dd& x) noexcept {
    return (x.hi < 0.0 || (x.hi == 0.0 && x.lo < 0.0)) ? -x : x;
}

// dd square root via Karp-Markstein Newton step from IEEE sqrt seed.
// Domain: x >= 0. Returns NaN for x < 0.
[[nodiscard]] inline dd sqrt(const dd& a) noexcept {
    if (a.hi < 0.0) {
        return dd(std::numeric_limits<double>::quiet_NaN(), 0.0);
    }
    if (a.hi == 0.0 && a.lo == 0.0) {
        return dd(0.0, 0.0);
    }
    const double x = 1.0 / std::sqrt(a.hi);
    const double ax = a.hi * x;
    const dd diff = a - dd(ax) * dd(ax);
    const auto r = fast_two_sum(ax, diff.hi * (x * 0.5) + diff.lo * (x * 0.5));
    // One extra refinement step guarantees full ~106-bit accuracy.
    const dd s0(r.s, r.e);
    const dd d2 = a - s0 * s0;
    return s0 + d2 / (s0 * 2.0);
}

// High-precision constants in dd (~31.9 decimal digits).
inline constexpr dd kPiDD{3.14159265358979311599796346854418516159, 1.22464679914735320717376402945839660463e-16};
inline constexpr dd kLn2DD{0.69314718055994528622676398299518041313, 2.31904681384629955841777150284752130330e-17};
inline constexpr dd kInvLn2DD{1.44269504088896338700465094007086008787, 2.03552737409310322871812079803306071190e-17};

// dd exponential using argument reduction x = k*ln(2) + r, |r| <= ln(2)/2,
// and 20-term Taylor series inside the reduced interval.
// Valid range: |x| < 709.0 (beyond IEEE binary64 overflow/underflow limits).
[[nodiscard]] inline dd exp(const dd& x) noexcept {
    if (x.hi > 709.782712893384) {
        return dd(std::numeric_limits<double>::infinity(), 0.0);
    }
    if (x.hi < -745.1332191019412) {
        return dd(0.0, 0.0);
    }
    const double k_real = std::round((x * kInvLn2DD).to_double());
    const auto k = static_cast<int>(k_real);
    const dd r = x - kLn2DD * k_real;
    // Scale further by 2^-4 so |s| <= ln(2)/32 < 0.0217 -> converges in 14 terms to <1e-34.
    const dd s = r * (1.0 / 16.0);
    dd sum(1.0);
    dd term(1.0);
    for (int n = 1; n <= 18; ++n) {
        term = term * s / dd(static_cast<double>(n));
        sum = sum + term;
        if (std::abs(term.hi) < 1e-34) {
            break;
        }
    }
    // Square 4 times to undo 2^-4 scaling.
    for (int i = 0; i < 4; ++i) {
        sum = sum * sum;
    }
    return dd(std::ldexp(sum.hi, k), std::ldexp(sum.lo, k));
}

// dd natural logarithm using Newton iteration on exp(y) - x = 0.
// Domain: x > 0.
[[nodiscard]] inline dd log(const dd& x) noexcept {
    if (x.hi <= 0.0) {
        return dd(x.hi == 0.0 ? -std::numeric_limits<double>::infinity()
                              : std::numeric_limits<double>::quiet_NaN(), 0.0);
    }
    dd y(std::log(x.hi));
    // Two Halley/Newton steps jump from 53-bit seed -> 106-bit accuracy.
    for (int i = 0; i < 3; ++i) {
        const dd ey = exp(y);
        y = y + (x - ey) / ey;
    }
    return y;
}

// dd sin and cos via range reduction mod (pi/2) and Taylor series on [-pi/4, pi/4].
inline void sincos(const dd& x, dd& out_sin, dd& out_cos) noexcept {
    const dd kHalfPi = kPiDD * 0.5;
    const dd kInvHalfPi = dd(1.0) / kHalfPi;
    const double q_real = std::round((x * kInvHalfPi).to_double());
    const dd r = x - kHalfPi * q_real;
    const dd r2 = r * r;

    // Sin series: r * (1 - r^2/3! + r^4/5! - ...)
    dd s_sum = r;
    dd s_term = r;
    for (int n = 1; n <= 16; ++n) {
        const double d = static_cast<double>(2 * n) * static_cast<double>(2 * n + 1);
        s_term = -(s_term * r2) / dd(d);
        s_sum = s_sum + s_term;
        if (std::abs(s_term.hi) < 1e-34) break;
    }

    // Cos series: 1 - r^2/2! + r^4/4! - ...
    dd c_sum(1.0);
    dd c_term(1.0);
    for (int n = 1; n <= 16; ++n) {
        const double d = static_cast<double>(2 * n - 1) * static_cast<double>(2 * n);
        c_term = -(c_term * r2) / dd(d);
        c_sum = c_sum + c_term;
        if (std::abs(c_term.hi) < 1e-34) break;
    }

    const int quadrant = static_cast<int>(std::fmod(std::fmod(q_real, 4.0) + 4.0, 4.0));
    switch (quadrant) {
        case 0: out_sin = s_sum; out_cos = c_sum; break;
        case 1: out_sin = c_sum; out_cos = -s_sum; break;
        case 2: out_sin = -s_sum; out_cos = -c_sum; break;
        default: out_sin = -c_sum; out_cos = s_sum; break;
    }
}

[[nodiscard]] inline dd sin(const dd& x) noexcept {
    dd s, c;
    sincos(x, s, c);
    return s;
}

[[nodiscard]] inline dd cos(const dd& x) noexcept {
    dd s, c;
    sincos(x, s, c);
    return c;
}

// Neumaier improved Kahan-Babuska compensated summation.
// Error bound: (2 + O(n*u))*u*sum(|x_i|) even when |x_i| > |sum|.
[[nodiscard]] inline double sum_neumaier(std::span<const double> values) noexcept {
    double s = 0.0;
    double c = 0.0;
    for (double x : values) {
        const double t = s + x;
        if (std::abs(s) >= std::abs(x)) {
            c += (s - t) + x;
        } else {
            c += (x - t) + s;
        }
        s = t;
    }
    return s + c;
}

// Ogita-Rump-Oishi Sum2 compensated summation using TwoSum.
// Effectively doubles working precision to ~106 bits during accumulation.
[[nodiscard]] inline dd sum_oro2(std::span<const double> values) noexcept {
    double p = 0.0;
    double s = 0.0;
    for (double x : values) {
        const auto t = two_sum(p, x);
        p = t.s;
        s += t.e;
    }
    const auto final_s = fast_two_sum(p, s);
    return dd(final_s.s, final_s.e);
}

// Ogita-Rump-Oishi Dot2 compensated dot product in ~2x precision.
[[nodiscard]] inline dd dot_oro2(std::span<const double> a, std::span<const double> b) noexcept {
    const std::size_t n = std::min(a.size(), b.size());
    double p = 0.0;
    double s = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto prod = two_prod(a[i], b[i]);
        const auto acc = two_sum(p, prod.s);
        p = acc.s;
        s += acc.e + prod.e;
    }
    const auto final_s = fast_two_sum(p, s);
    return dd(final_s.s, final_s.e);
}

// Exact Shewchuk-style adaptive non-overlapping expansion summation.
// Grow-Expansion: returns exact binary64 result rounded once at the very end,
// eliminating catastrophic cancellation regardless of condition number.
namespace expansion_detail {
inline double grow(double q,double* e,std::size_t& n) noexcept {
    std::size_t written=0;
    for(std::size_t j=0;j<n;++j) {
        const auto t=two_sum(q,e[j]);
        q=t.s;
        if(t.e!=0.) e[written++]=t.e;
    }
    n=written;
    return q;
}
// Merge high components without overwriting unread low terms. When the
// residual is exactly half an ulp, the next lower part can break the tie.
inline double finish(const double* e,std::size_t n) noexcept {
    if(!n) return 0.;
    double h=e[--n];
    while(n) {
        auto t=two_sum(h,e[--n]);
        h=t.s;
        if(t.e==0.) continue;
        if(n && std::signbit(t.e)==std::signbit(e[n-1])) {
            const double step=t.e+t.e;
            const double candidate=h+step;
            if(candidate-h==step) h=candidate;
        }
        break;
    }
    return h;
}
}
class ExactExpansion {
public:
    void reserve(std::size_t n) { e_.reserve(n); }
    void clear() noexcept { e_.clear(); }
    void add(double b) {
        if(b==0.)return;
        auto n=e_.size();
        const double q=expansion_detail::grow(b,e_.data(),n);
        e_.resize(n);
        if(q!=0.) e_.push_back(q);
    }
    [[nodiscard]] double value() const noexcept {
        return expansion_detail::finish(e_.data(),e_.size());
    }

    [[nodiscard]] std::size_t components() const noexcept { return e_.size(); }

private:
    std::vector<double> e_;
};

[[nodiscard]] inline double exact_sum(std::span<const double> values) {
    // For short inputs grow the same expansion in a fixed buffer.
    if (values.size() <= 8) {
        double e[8];
        std::size_t n=0;
        for(double b:values) {
            if(b==0.)continue;
            double q=expansion_detail::grow(b,e,n);
            if(q!=0.)e[n++]=q;
        }
        return expansion_detail::finish(e,n);
    }
    ExactExpansion exp;
    exp.reserve(std::min<std::size_t>(values.size(), 64));
    for (double v : values) {
        exp.add(v);
    }
    return exp.value();
}

} // namespace mtb::math::mod01
