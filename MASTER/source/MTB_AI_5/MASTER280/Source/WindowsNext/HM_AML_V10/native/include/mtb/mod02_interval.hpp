#pragma once
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 02: Interval Arithmetic and Certified Error Bounds
//
// Guarantees:
//   For every true mathematical operation op and exact inputs a in A, b in B,
//   the returned interval [lo, hi] satisfies: op(a, b) in [lo, hi].
//   Uses outward-directed rounding via std::nextafter(+/-inf) for total
//   portability across GCC/Clang/MSVC/HIP plus optional hardware rounding mode.
//
// Includes:
//   - Closed real intervals [lo, hi] with verified +, -, *, /, sqr, sqrt, exp, log
//   - Centered form enclosure to mitigate the interval dependency problem
//   - Verified Krawczyk operator for certifying existence & uniqueness of roots
//
// References:
//   Moore, Kearfott, Cloud (2009) Introduction to Interval Analysis (SIAM);
//   Krawczyk (1969) Computing 4:187-201; Rump (2010) Acta Numerica.

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>

namespace mtb::math::mod02 {

// Outward rounding helpers (strictly conservative by 1 ULP when needed;
// immune to compilers that omit -frounding-math optimizations).
[[nodiscard]] inline double round_down(double x) noexcept {
    if (std::isnan(x) || x == -std::numeric_limits<double>::infinity()) return x;
    return std::nextafter(x, -std::numeric_limits<double>::infinity());
}

[[nodiscard]] inline double round_up(double x) noexcept {
    if (std::isnan(x) || x == std::numeric_limits<double>::infinity()) return x;
    return std::nextafter(x, std::numeric_limits<double>::infinity());
}

class Interval {
public:
    double lo = 0.0;
    double hi = 0.0;

    constexpr Interval() noexcept = default;
    constexpr explicit Interval(double point) noexcept : lo(point), hi(point) {}
    constexpr Interval(double l, double h) noexcept : lo(l), hi(h) {}

    [[nodiscard]] static Interval entire() noexcept {
        return Interval(-std::numeric_limits<double>::infinity(),
                        std::numeric_limits<double>::infinity());
    }

    [[nodiscard]] static Interval from_point_outward(double exact_approx) noexcept {
        return Interval(round_down(exact_approx), round_up(exact_approx));
    }

    [[nodiscard]] constexpr bool is_empty() const noexcept {
        return std::isnan(lo) || std::isnan(hi) || lo > hi;
    }

    [[nodiscard]] constexpr bool is_bounded() const noexcept {
        return std::isfinite(lo) && std::isfinite(hi);
    }

    [[nodiscard]] constexpr bool contains(double x) const noexcept {
        return !is_empty() && x >= lo && x <= hi;
    }

    [[nodiscard]] constexpr bool contains(const Interval& other) const noexcept {
        return !is_empty() && !other.is_empty() && lo <= other.lo && other.hi <= hi;
    }

    [[nodiscard]] constexpr bool strictly_inside(const Interval& outer) const noexcept {
        return !is_empty() && !outer.is_empty() && outer.lo < lo && hi < outer.hi;
    }

    [[nodiscard]] double midpoint() const noexcept {
        return lo + 0.5 * (hi - lo);
    }

    [[nodiscard]] double width() const noexcept {
        return round_up(hi - lo);
    }

    [[nodiscard]] double radius() const noexcept {
        const double m = midpoint();
        return std::max(round_up(m - lo), round_up(hi - m));
    }

    [[nodiscard]] double mag() const noexcept {
        return std::max(std::abs(lo), std::abs(hi));
    }

    [[nodiscard]] double mig() const noexcept {
        if (contains(0.0)) return 0.0;
        return std::min(std::abs(lo), std::abs(hi));
    }

    [[nodiscard]] friend Interval hull(const Interval& a, const Interval& b) noexcept {
        return Interval(std::min(a.lo, b.lo), std::max(a.hi, b.hi));
    }

    [[nodiscard]] friend Interval intersect(const Interval& a, const Interval& b) noexcept {
        const double l = std::max(a.lo, b.lo);
        const double h = std::min(a.hi, b.hi);
        if (l > h) {
            const double nan = std::numeric_limits<double>::quiet_NaN();
            return Interval(nan, nan);
        }
        return Interval(l, h);
    }

    [[nodiscard]] Interval operator-() const noexcept {
        return Interval(-hi, -lo);
    }

    [[nodiscard]] friend Interval operator+(const Interval& a, const Interval& b) noexcept {
        return Interval(round_down(a.lo + b.lo), round_up(a.hi + b.hi));
    }

    [[nodiscard]] friend Interval operator-(const Interval& a, const Interval& b) noexcept {
        return Interval(round_down(a.lo - b.hi), round_up(a.hi - b.lo));
    }

    [[nodiscard]] friend Interval operator*(const Interval& a, const Interval& b) noexcept {
        const double p1 = a.lo * b.lo;
        const double p2 = a.lo * b.hi;
        const double p3 = a.hi * b.lo;
        const double p4 = a.hi * b.hi;
        const double mn = std::min({p1, p2, p3, p4});
        const double mx = std::max({p1, p2, p3, p4});
        return Interval(round_down(mn), round_up(mx));
    }

    [[nodiscard]] friend Interval operator/(const Interval& a, const Interval& b) noexcept {
        if (b.contains(0.0)) {
            return Interval::entire();
        }
        const double inv_lo = round_down(1.0 / b.hi);
        const double inv_hi = round_up(1.0 / b.lo);
        return a * Interval(inv_lo, inv_hi);
    }
};

// For positive, interior normal binary64 squares, the adjacent bit pattern
// is the exact nextafter result. Keep libm for zero, subnormal, boundaries,
// overflow, NaNs and any non-binary64 host. This preserves the conservative
// outward interval (including zero-crossing behavior) and edge handling.
template <bool Up> [[nodiscard]] inline double round_square_bound(double x) noexcept {
    if constexpr (sizeof(double) == sizeof(std::uint64_t) &&
                  std::numeric_limits<double>::is_iec559 &&
                  std::numeric_limits<double>::digits == 53) {
        if (x > std::numeric_limits<double>::min() &&
            x < std::numeric_limits<double>::max()) {
            std::uint64_t bits;
            std::memcpy(&bits, &x, sizeof bits);
            if constexpr (Up) ++bits;
            else --bits;
            double adjacent;
            std::memcpy(&adjacent, &bits, sizeof adjacent);
            return adjacent;
        }
    }
    if constexpr (Up) return round_up(x);
    else return round_down(x);
}

// Monotone verified square (tighter than x * x when 0 in x).
[[nodiscard]] inline Interval sqr(const Interval& x) noexcept {
    if (x.contains(0.0)) {
        const double m = x.mag();
        return Interval(0.0, round_square_bound<true>(m * m));
    }
    const double a = x.lo * x.lo;
    const double b = x.hi * x.hi;
    return Interval(round_square_bound<false>(std::min(a, b)), round_square_bound<true>(std::max(a, b)));
}

// Verified square root enclosure. Assumes x.hi >= 0; clamps negative lower bound to 0.
[[nodiscard]] inline Interval sqrt(const Interval& x) noexcept {
    if (x.hi < 0.0) {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        return Interval(nan, nan);
    }
    const double lo_clamped = std::max(0.0, x.lo);
    const double l = (lo_clamped == 0.0) ? 0.0 : round_down(std::sqrt(lo_clamped));
    const double h = (x.hi == 0.0) ? 0.0 : round_up(std::sqrt(x.hi));
    return Interval(l, h);
}

// Verified exponential enclosure. Conservative 2-ULP outward margin accounts
// for non-correctly-rounded libm exp() implementations across platforms.
[[nodiscard]] inline Interval exp(const Interval& x) noexcept {
    auto outward_exp_lo = [](double v) noexcept {
        const double r = std::exp(v);
        if (r == 0.0) return 0.0;
        return round_down(round_down(r));
    };
    auto outward_exp_hi = [](double v) noexcept {
        const double r = std::exp(v);
        if (!std::isfinite(r)) return std::numeric_limits<double>::infinity();
        return round_up(round_up(r));
    };
    return Interval(outward_exp_lo(x.lo), outward_exp_hi(x.hi));
}

// Verified natural logarithm enclosure. Domain: x.lo > 0.
[[nodiscard]] inline Interval log(const Interval& x) noexcept {
    if (x.lo <= 0.0) {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        return Interval(nan, nan);
    }
    return Interval(round_down(round_down(std::log(x.lo))),
                    round_up(round_up(std::log(x.hi))));
}

// Certified pi enclosure containing true mathematical pi.
inline const Interval kPiInterval(
    3.141592653589793115997963468544, // < pi
    3.141592653589793560087173318607  // > pi
);

// Sine enclosure assuming endpoint libm error <= two adjacent floats via monotonicity and stationary points (pi/2 + k*pi).
[[nodiscard]] inline Interval sin(const Interval& x) noexcept {
    if (x.is_empty()) return x;
    if (!x.is_bounded() || x.width() >= 2.0 * kPiInterval.lo) {
        return Interval(-1.0, 1.0);
    }
    // Check conservative boundary values plus exact extrema check.
    const double s_lo = std::sin(x.lo);
    const double s_hi = std::sin(x.hi);
    double mn = round_down(round_down(std::min(s_lo, s_hi)));
    double mx = round_up(round_up(std::max(s_lo, s_hi)));
    // Bound the phase before deciding whether the interval spans an extremum.
    const Interval turns = (x / kPiInterval) * Interval(0.5);
    const auto spans_integer = [](Interval phase) {
        return std::ceil(phase.lo) <= std::floor(phase.hi);
    };
    if (spans_integer(turns - Interval(0.25))) mx = 1.0;
    if (spans_integer(turns + Interval(0.25))) mn = -1.0;
    return Interval(std::max(-1.0, mn), std::min(1.0, mx));
}

// Centered form enclosure: f(X) subseteq f(m) + f'(X) * (X - m).
// Eliminates O(w) dependency overestimation when f'(X) is narrow around m.
template <typename PointFn, typename DerivIntervalFn>
[[nodiscard]] inline Interval centered_form(
    const Interval& x,
    PointFn&& f_point,
    DerivIntervalFn&& df_interval) {
    const double m = x.midpoint();
    const Interval fm = Interval::from_point_outward(f_point(m));
    const Interval dfx = df_interval(x);
    const Interval delta = x - Interval(m);
    return fm + dfx * delta;
}

// Krawczyk root certification result for scalar equation f(x) = 0 on X.
struct KrawczykResult {
    bool certified_unique = false;
    Interval enclosure{};
    double contraction_factor = 0.0;
    int iterations = 0;
};

// Krawczyk operator:
//   K(X) = m - Y * f(m) + (1 - Y * f'(X)) * (X - m), where Y ≈ 1 / f'(m).
// Theorem (Krawczyk 1969): if K(X) strictly_inside X, then f has a UNIQUE
// simple root x* inside K(X) subseteq X.
template <typename PointFn, typename DerivPointFn, typename DerivIntervalFn>
[[nodiscard]] inline KrawczykResult certify_root_krawczyk(
    Interval x,
    PointFn&& f_point,
    DerivPointFn&& df_point,
    DerivIntervalFn&& df_interval,
    int max_iters = 24) {
    KrawczykResult out{};
    out.enclosure = x;

    for (int iter = 1; iter <= max_iters; ++iter) {
        const double m = x.midpoint();
        const double dfm = df_point(m);
        if (dfm == 0.0 || !std::isfinite(dfm)) {
            break;
        }
        const Interval y = Interval::from_point_outward(1.0 / dfm);
        const Interval fm = Interval::from_point_outward(f_point(m));
        const Interval dfx = df_interval(x);
        const Interval factor = Interval(1.0) - y * dfx;
        const Interval k = Interval(m) - y * fm + factor * (x - Interval(m));

        out.contraction_factor = factor.mag();
        out.iterations = iter;

        if (k.strictly_inside(x)) {
            out.certified_unique = true;
            x = intersect(x, k);
            out.enclosure = x;
            if (x.width() <= 4.0 * std::numeric_limits<double>::epsilon() * std::max(1.0, x.mag())) {
                break;
            }
        } else {
            const Interval next = intersect(x, k);
            if (next.is_empty()) {
                // Proven NO root exists inside x.
                out.certified_unique = false;
                out.enclosure = next;
                break;
            }
            x = next;
            out.enclosure = x;
        }
    }
    return out;
}

} // namespace mtb::math::mod02
