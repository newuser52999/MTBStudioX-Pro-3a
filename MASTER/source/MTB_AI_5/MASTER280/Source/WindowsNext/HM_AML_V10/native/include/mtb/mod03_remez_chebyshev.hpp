#pragma once
#include <initializer_list>
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 03: Advanced Remez and Chebyshev Approximation
//
// Algorithms:
//   - Chebyshev series construction via discrete orthogonality (Clenshaw evaluation)
//   - Barycentric Chebyshev interpolation (second kind, Lebesgue optimal O(log n))
//   - Double-double (dd) precision Remez Exchange Algorithm in the Chebyshev basis
//     (avoids catastrophic Vandermonde ill-conditioning at degrees n >= 12)
//   - Equioscillation ratio verification (|e_min| / |e_max| -> 1.0)
//   - Estrin / Horner double-precision polynomial evaluation utilities
//
// References:
//   Remez (1934); Trefethen (2019) Approximation Theory and Approximation Practice (SIAM);
//   Pachon & Trefethen (2009) BIT Numer. Math. 49:721-741.

#include "mtb/mod01_high_precision.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

namespace mtb::math::mod03 {

using mtb::math::mod01::dd;

struct ChebyshevFit {
    double a = -1.0;
    double b = 1.0;
    std::vector<double> coeffs; // T_0..T_n with standard 0.5 scaling on c_0 handled in clenshaw
    double estimated_tail_error = 0.0;
};

struct RemezResult {
    int degree = 0;
    double a = -1.0;
    double b = 1.0;
    std::vector<dd> cheb_coeffs_dd;   // Coefficients in Chebyshev basis T_k(t), t in [-1, 1]
    std::vector<double> cheb_coeffs;  // Rounded double coefficients
    std::vector<double> mono_coeffs;  // Power-basis coefficients in t in [-1, 1]
    double max_error = 0.0;
    double min_extrema_error = 0.0;
    double equioscillation_ratio = 0.0; // min|e_i| / max|e_i|, ideal = 1.0
    int iterations = 0;
    bool converged = false;
};

// Map x in [a, b] to t in [-1, 1] in dd precision.
[[nodiscard]] inline dd map_to_unit_dd(const dd& x, const dd& a, const dd& b) noexcept {
    return (x * 2.0 - (a + b)) / (b - a);
}

[[nodiscard]] inline dd map_from_unit_dd(const dd& t, const dd& a, const dd& b) noexcept {
    return (a + b) * 0.5 + (b - a) * 0.5 * t;
}

// Clenshaw recurrence for sum_{k=0}^n c_k T_k(t), t in [-1, 1] (no 0.5 factor on c_0).
template<class Scalar,class V> inline Scalar eval_chebyshev_clenshaw_view(const V& coeffs, const Scalar& t) noexcept {
    const std::size_t n = coeffs.size();
    if (n == 0) return Scalar(0.0);
    if (n == 1) return coeffs.begin()[0];
    Scalar b_kp1(0.0);
    Scalar b_kp2(0.0);
    const Scalar two_t = t + t;
    for (std::size_t k = n - 1; k >= 1; --k) {
        const Scalar b_k = two_t * b_kp1 - b_kp2 + coeffs.begin()[k];
        b_kp2 = b_kp1;
        b_kp1 = b_k;
    }
    return t * b_kp1 - b_kp2 + coeffs.begin()[0];
}
template<class Scalar> [[nodiscard]] inline Scalar eval_chebyshev_clenshaw(const std::vector<Scalar>& coeffs, const Scalar& t) noexcept { return eval_chebyshev_clenshaw_view<Scalar>(coeffs,t); }
template<class Scalar> [[nodiscard]] inline Scalar eval_chebyshev_clenshaw(std::initializer_list<Scalar> coeffs, const Scalar& t) noexcept { return eval_chebyshev_clenshaw_view<Scalar>(coeffs,t); }


// Construct degree-n Chebyshev series interpolant using first-kind Gauss-Chebyshev nodes.
template <typename Func>
[[nodiscard]] inline ChebyshevFit fit_chebyshev(Func&& f, double a, double b, int degree) {
    if (degree < 0 || !(b > a)) {
        throw std::invalid_argument("fit_chebyshev requires degree >= 0 and b > a");
    }
    const int n = degree + 1;
    std::vector<double> fvals(static_cast<std::size_t>(n));
    constexpr double kPi = 3.1415926535897932384626433832795;

    for (int k = 0; k < n; ++k) {
        const double theta = kPi * (static_cast<double>(k) + 0.5) / static_cast<double>(n);
        const double t = std::cos(theta);
        const double x = 0.5 * (a + b) + 0.5 * (b - a) * t;
        fvals[static_cast<std::size_t>(k)] = f(x);
    }

    ChebyshevFit fit{};
    fit.a = a;
    fit.b = b;
    fit.coeffs.assign(static_cast<std::size_t>(n), 0.0);
    const double scale = 2.0 / static_cast<double>(n);
    for (int j = 0; j < n; ++j) {
        double sum = 0.0;
        for (int k = 0; k < n; ++k) {
            const double theta = kPi * (static_cast<double>(k) + 0.5) / static_cast<double>(n);
            sum += fvals[static_cast<std::size_t>(k)] * std::cos(static_cast<double>(j) * theta);
        }
        fit.coeffs[static_cast<std::size_t>(j)] = (j == 0 ? 0.5 : 1.0) * scale * sum;
    }
    fit.estimated_tail_error = std::abs(fit.coeffs.back());
    return fit;
}

[[nodiscard]] inline double eval_chebyshev(const ChebyshevFit& fit, double x) noexcept {
    const double t = (2.0 * x - (fit.a + fit.b)) / (fit.b - fit.a);
    return eval_chebyshev_clenshaw(fit.coeffs, t);
}

// Barycentric Chebyshev interpolation at second-kind (Chebyshev-Lobatto) nodes.
// Backward-stable evaluation in O(n) operations (Berrut & Trefethen 2004).
struct BarycentricChebyshev {
    double a = -1.0;
    double b = 1.0;
    std::vector<double> nodes_t;
    std::vector<double> values;
    std::vector<double> weights;

    template <typename Func>
    static BarycentricChebyshev build(Func&& f, double a, double b, int degree) {
        if (degree < 1 || !(b > a)) {
            throw std::invalid_argument("BarycentricChebyshev requires degree >= 1 and b > a");
        }
        BarycentricChebyshev interp{};
        interp.a = a;
        interp.b = b;
        const int n = degree;
        interp.nodes_t.resize(static_cast<std::size_t>(n + 1));
        interp.values.resize(static_cast<std::size_t>(n + 1));
        interp.weights.resize(static_cast<std::size_t>(n + 1));
        constexpr double kPi = 3.1415926535897932384626433832795;

        for (int j = 0; j <= n; ++j) {
            const double t = std::cos(kPi * static_cast<double>(j) / static_cast<double>(n));
            const double x = 0.5 * (a + b) + 0.5 * (b - a) * t;
            interp.nodes_t[static_cast<std::size_t>(j)] = t;
            interp.values[static_cast<std::size_t>(j)] = f(x);
            double w = (j % 2 == 0) ? 1.0 : -1.0;
            if (j == 0 || j == n) w *= 0.5;
            interp.weights[static_cast<std::size_t>(j)] = w;
        }
        return interp;
    }

    [[nodiscard]] double eval(double x) const noexcept {
        const double t = (2.0 * x - (a + b)) / (b - a);
        double num = 0.0;
        double den = 0.0;
        for (std::size_t j = 0; j < nodes_t.size(); ++j) {
            const double diff = t - nodes_t[j];
            if (diff == 0.0) {
                return values[j];
            }
            const double term = weights[j] / diff;
            num += term * values[j];
            den += term;
        }
        return num / den;
    }
};

// Solve dense linear system A*x = b in double-double precision using Gaussian
// elimination with complete row pivoting.
[[nodiscard]] inline bool solve_linear_dd(
    std::vector<std::vector<dd>> A,
    std::vector<dd> b,
    std::vector<dd>& x_out) {
    const std::size_t n = b.size();
    x_out.assign(n, dd(0.0));
    for (std::size_t k = 0; k < n; ++k) {
        std::size_t pivot = k;
        dd max_val = mtb::math::mod01::abs(A[k][k]);
        for (std::size_t i = k + 1; i < n; ++i) {
            const dd v = mtb::math::mod01::abs(A[i][k]);
            if (v > max_val) {
                max_val = v;
                pivot = i;
            }
        }
        if (max_val.hi < 1e-30) {
            return false;
        }
        if (pivot != k) {
            std::swap(A[k], A[pivot]);
            std::swap(b[k], b[pivot]);
        }
        for (std::size_t i = k + 1; i < n; ++i) {
            const dd factor = A[i][k] / A[k][k];
            A[i][k] = dd(0.0);
            for (std::size_t j = k + 1; j < n; ++j) {
                A[i][j] = A[i][j] - factor * A[k][j];
            }
            b[i] = b[i] - factor * b[k];
        }
    }
    for (std::size_t i = n; i-- > 0;) {
        dd sum = b[i];
        for (std::size_t j = i + 1; j < n; ++j) {
            sum = sum - A[i][j] * x_out[j];
        }
        x_out[i] = sum / A[i][i];
    }
    return true;
}

// Convert Chebyshev basis coefficients on t in [-1, 1] to monomial basis in dd.
[[nodiscard]] inline std::vector<double> chebyshev_to_monomial(const std::vector<dd>& c) {
    const std::size_t n = c.size();
    std::vector<dd> mono(n, dd(0.0));
    if (n == 0) return {};

    std::vector<dd> t_prev(n, dd(0.0));
    std::vector<dd> t_curr(n, dd(0.0));
    t_prev[0] = dd(1.0);
    mono[0] = mono[0] + c[0];

    if (n >= 2) {
        t_curr[1] = dd(1.0);
        mono[1] = mono[1] + c[1];
    }
    for (std::size_t k = 2; k < n; ++k) {
        std::vector<dd> t_next(n, dd(0.0));
        for (std::size_t j = 0; j < k; ++j) {
            t_next[j + 1] = t_next[j + 1] + t_curr[j] * 2.0;
        }
        for (std::size_t j = 0; j <= k - 2; ++j) {
            t_next[j] = t_next[j] - t_prev[j];
        }
        for (std::size_t j = 0; j <= k; ++j) {
            mono[j] = mono[j] + c[k] * t_next[j];
        }
        t_prev = std::move(t_curr);
        t_curr = std::move(t_next);
    }

    std::vector<double> out(n);
    for (std::size_t j = 0; j < n; ++j) {
        out[j] = mono[j].to_double();
    }
    return out;
}

// Remez Exchange Algorithm computed internally in double-double (dd) precision.
// Callable f_dd must accept `const dd& x` and return `dd`.
// Solves: sum_{k=0}^n c_k T_k(t_i) + (-1)^i E = f(x_i) for i = 0..n+1.
template <typename FuncDD>
[[nodiscard]] inline RemezResult remez_exchange_dd(
    FuncDD&& f_dd,
    double a_dbl,
    double b_dbl,
    int degree,
    int max_iters = 25,
    double tol_ratio = 1e-12) {
    if (degree < 1 || !(b_dbl > a_dbl)) {
        throw std::invalid_argument("remez_exchange_dd requires degree >= 1 and b > a");
    }
    const dd a(a_dbl);
    const dd b(b_dbl);
    const std::size_t n = static_cast<std::size_t>(degree);
    const std::size_t m = n + 2; // Number of equioscillation reference points

    // Initialize reference points with Chebyshev extrema cos(i*pi/(n+1)) reversed to [-1, 1].
    std::vector<dd> ref_t(m);
    for (std::size_t i = 0; i < m; ++i) {
        const dd angle = mtb::math::mod01::kPiDD * static_cast<double>(m - 1 - i)
                         / dd(static_cast<double>(n + 1));
        ref_t[i] = mtb::math::mod01::cos(angle);
    }

    RemezResult res{};
    res.degree = degree;
    res.a = a_dbl;
    res.b = b_dbl;

    const std::size_t grid_count = std::max<std::size_t>(512, 64 * m);
    std::vector<dd> grid_t(grid_count);
    for (std::size_t k = 0; k < grid_count; ++k) {
        const dd u = dd(static_cast<double>(k)) / dd(static_cast<double>(grid_count - 1));
        // Mild Chebyshev clustering near endpoints captures steep boundary extrema.
        const dd angle = mtb::math::mod01::kPiDD * (dd(1.0) - u);
        grid_t[k] = mtb::math::mod01::cos(angle);
    }

    std::vector<dd> coeffs(n + 1, dd(0.0));
    std::vector<dd> sol;

    for (int iter = 1; iter <= max_iters; ++iter) {
        res.iterations = iter;
        // Build (n+2) x (n+2) Chebyshev system.
        std::vector<std::vector<dd>> A(m, std::vector<dd>(m, dd(0.0)));
        std::vector<dd> rhs(m, dd(0.0));

        for (std::size_t i = 0; i < m; ++i) {
            const dd t = ref_t[i];
            dd tk_prev(1.0);
            dd tk_curr = t;
            A[i][0] = dd(1.0);
            if (n >= 1) A[i][1] = t;
            for (std::size_t k = 2; k <= n; ++k) {
                const dd tk_next = t * 2.0 * tk_curr - tk_prev;
                A[i][k] = tk_next;
                tk_prev = tk_curr;
                tk_curr = tk_next;
            }
            A[i][n + 1] = (i % 2 == 0) ? dd(1.0) : dd(-1.0);
            rhs[i] = f_dd(map_from_unit_dd(t, a, b));
        }

        if (!solve_linear_dd(std::move(A), std::move(rhs), sol)) {
            break;
        }
        for (std::size_t k = 0; k <= n; ++k) {
            coeffs[k] = sol[k];
        }

        // Evaluate error e(t) = f(x(t)) - p(t) on dense Chebyshev-clustered grid.
        std::vector<dd> err(grid_count);
        dd max_abs(0.0);
        for (std::size_t k = 0; k < grid_count; ++k) {
            const dd x = map_from_unit_dd(grid_t[k], a, b);
            const dd e = f_dd(x) - eval_chebyshev_clenshaw(coeffs, grid_t[k]);
            err[k] = e;
            const dd ae = mtb::math::mod01::abs(e);
            if (ae > max_abs) max_abs = ae;
        }

        // Locate alternating extrema using sign-change bracketing + golden-section refinement.
        std::vector<dd> new_ref_t;
        new_ref_t.reserve(m);
        auto refine_extremum = [&](dd left, dd right, bool want_max) -> dd {
            constexpr double kPhi = 0.6180339887498948482;
            dd c = right - (right - left) * kPhi;
            dd d = left + (right - left) * kPhi;
            auto eval_e = [&](const dd& t) {
                const dd e = f_dd(map_from_unit_dd(t, a, b)) - eval_chebyshev_clenshaw(coeffs, t);
                return want_max ? e : -e;
            };
            dd fc = eval_e(c);
            dd fd = eval_e(d);
            for (int gs = 0; gs < 38; ++gs) {
                if (fc < fd) {
                    left = c;
                    c = d;
                    fc = fd;
                    d = left + (right - left) * kPhi;
                    fd = eval_e(d);
                } else {
                    right = d;
                    d = c;
                    fd = fc;
                    c = right - (right - left) * kPhi;
                    fc = eval_e(c);
                }
            }
            return (left + right) * 0.5;
        };

        // Partition grid into runs of identical sign, pick peak magnitude per run.
        struct RunPeak {
            std::size_t idx;
            dd val;
            int sign;
        };
        std::vector<RunPeak> peaks;
        std::size_t start = 0;
        auto sign_of = [](const dd& v) -> int {
            return (v.hi > 0.0 || (v.hi == 0.0 && v.lo > 0.0)) ? 1 : -1;
        };
        while (start < grid_count) {
            const int sgn = sign_of(err[start]);
            std::size_t best_idx = start;
            dd best_abs = mtb::math::mod01::abs(err[start]);
            std::size_t end = start + 1;
            while (end < grid_count && sign_of(err[end]) == sgn) {
                const dd ae = mtb::math::mod01::abs(err[end]);
                if (ae > best_abs) {
                    best_abs = ae;
                    best_idx = end;
                }
                ++end;
            }
            peaks.push_back({best_idx, err[best_idx], sgn});
            start = end;
        }

        // Select the m alternating peaks with largest minimum magnitude.
        if (peaks.size() >= m) {
            // Simple pruning: repeatedly drop the smallest interior peak or smaller endpoint
            // while keeping strict sign alternation.
            std::vector<RunPeak> kept = peaks;
            if (kept.size() > m) {
                // Keep exact top alternating sequence of length m via greedy DP fallback.
                // Prefer indices closest to original m-point extrema when peaks.size() == m+1.
                while (kept.size() > m) {
                    std::size_t drop = 0;
                    dd min_a = mtb::math::mod01::abs(kept[0].val);
                    for (std::size_t i = 1; i < kept.size(); ++i) {
                        const dd ai = mtb::math::mod01::abs(kept[i].val);
                        if (ai < min_a) {
                            min_a = ai;
                            drop = i;
                        }
                    }
                    kept.erase(kept.begin() + static_cast<std::ptrdiff_t>(drop));
                    // Re-enforce alternation by merging adjacent same-sign entries.
                    for (std::size_t i = 1; i < kept.size();) {
                        if (kept[i].sign == kept[i - 1].sign) {
                            if (mtb::math::mod01::abs(kept[i].val) >= mtb::math::mod01::abs(kept[i - 1].val)) {
                                kept.erase(kept.begin() + static_cast<std::ptrdiff_t>(i - 1));
                            } else {
                                kept.erase(kept.begin() + static_cast<std::ptrdiff_t>(i));
                            }
                        } else {
                            ++i;
                        }
                    }
                    if (kept.size() < m) break;
                }
            }
            if (kept.size() == m) {
                for (const auto& pk : kept) {
                    if (pk.idx == 0 || pk.idx + 1 == grid_count) {
                        new_ref_t.push_back(grid_t[pk.idx]);
                    } else {
                        new_ref_t.push_back(refine_extremum(
                            grid_t[pk.idx - 1],
                            grid_t[pk.idx + 1],
                            pk.sign > 0));
                    }
                }
            }
        }

        if (new_ref_t.size() == m) {
            dd min_ext(std::numeric_limits<double>::infinity());
            dd max_ext(0.0);
            for (const auto& t : new_ref_t) {
                const dd ae = mtb::math::mod01::abs(
                    f_dd(map_from_unit_dd(t, a, b)) - eval_chebyshev_clenshaw(coeffs, t));
                if (ae < min_ext) min_ext = ae;
                if (ae > max_ext) max_ext = ae;
            }
            res.max_error = std::max(max_abs.to_double(), max_ext.to_double());
            res.min_extrema_error = min_ext.to_double();
            res.equioscillation_ratio = (res.max_error > 0.0)
                ? (res.min_extrema_error / res.max_error)
                : 1.0;
            ref_t = std::move(new_ref_t);

            if (1.0 - res.equioscillation_ratio <= tol_ratio || res.max_error <= 1e-29) {
                res.converged = true;
                break;
            }
        } else {
            res.max_error = max_abs.to_double();
            break;
        }
    }

    res.cheb_coeffs_dd = coeffs;
    res.cheb_coeffs.resize(coeffs.size());
    for (std::size_t k = 0; k < coeffs.size(); ++k) {
        res.cheb_coeffs[k] = coeffs[k].to_double();
    }
    res.mono_coeffs = chebyshev_to_monomial(coeffs);
    return res;
}

[[nodiscard]] inline double eval_monomial_horner(
    const std::vector<double>& c,
    double t) noexcept {
    if (c.empty()) return 0.0;
    double acc = c.back();
    for (std::size_t i = c.size() - 1; i-- > 0;) {
        acc = acc * t + c[i];
    }
    return acc;
}

} // namespace mtb::math::mod03
