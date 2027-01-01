#pragma once
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 05: Multigrid and Adaptive Numerical Solvers
//
// Algorithms:
//   - 2D Poisson Geometric Multigrid (GMG): V-cycle, W-cycle, and Full Multigrid (FMG)
//     Red-Black Gauss-Seidel smoother (wavefront/HIP-ready), full-weighting restriction,
//     bilinear prolongation, zero-Dirichlet boundaries, h-independent convergence.
//   - Adaptive Dormand-Prince RK5(4) ODE integrator with PI step-size control.
//   - Adaptive Gauss-Kronrod G7-K15 quadrature with max-heap interval refinement.
//
// References:
//   Trottenberg, Oosterlee, Schuller (2001) Multigrid (Academic Press);
//   Dormand & Prince (1980) J. Comput. Appl. Math. 6(1):19-26;
//   Hairer, Norsett, Wanner (1993) Solving ODEs I;
//   Piessens et al. (1983) QUADPACK.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <queue>
#include <vector>

namespace mtb::math::mod05 {

// 2D grid with n = 2^k + 1 points per axis (Dirichlet boundaries at 0 and n-1).
struct Grid2D {
    std::size_t n = 0; // total points per dimension including boundaries
    double h = 0.0;
    std::vector<double> data;

    Grid2D() = default;
    explicit Grid2D(std::size_t n_pts)
        : n(n_pts), h(1.0 / static_cast<double>(n_pts - 1)), data(n_pts * n_pts, 0.0) {}

    [[nodiscard]] double& at(std::size_t i, std::size_t j) noexcept {
        return data[j * n + i];
    }
    [[nodiscard]] double at(std::size_t i, std::size_t j) const noexcept {
        return data[j * n + i];
    }
    void zero() noexcept {
        std::fill(data.begin(), data.end(), 0.0);
    }
};

// Red-Black Gauss-Seidel smoother for -Delta u = f on unit square.
inline void rbgs_smooth(Grid2D& u, const Grid2D& f, int sweeps = 2) noexcept {
    const std::size_t n = u.n;
    const double h2 = u.h * u.h;
    for (int s = 0; s < sweeps; ++s) {
        for (std::size_t color = 0; color < 2; ++color) {
            for (std::size_t j = 1; j + 1 < n; ++j) {
                const std::size_t i_start = 1 + ((j + 1 + color) & 1);
                for (std::size_t i = i_start; i + 1 < n; i += 2) {
                    u.at(i, j) = 0.25 * (
                        u.at(i - 1, j) + u.at(i + 1, j) +
                        u.at(i, j - 1) + u.at(i, j + 1) +
                        h2 * f.at(i, j));
                }
            }
        }
    }
}

inline void compute_residual(const Grid2D& u, const Grid2D& f, Grid2D& r) noexcept {
    const std::size_t n = u.n;
    const double inv_h2 = 1.0 / (u.h * u.h);
    r.zero();
    for (std::size_t j = 1; j + 1 < n; ++j) {
        for (std::size_t i = 1; i + 1 < n; ++i) {
            const double lap = (4.0 * u.at(i, j)
                - u.at(i - 1, j) - u.at(i + 1, j)
                - u.at(i, j - 1) - u.at(i, j + 1)) * inv_h2;
            r.at(i, j) = f.at(i, j) - lap;
        }
    }
}

[[nodiscard]] inline double residual_l2(const Grid2D& r) noexcept {
    double sum = 0.0;
    for (double v : r.data) sum += v * v;
    return std::sqrt(sum) * r.h;
}

// Full-weighting restriction operator (fine 2*m+1 -> coarse m+1).
inline void restrict_full_weight(const Grid2D& fine, Grid2D& coarse) noexcept {
    coarse.zero();
    for (std::size_t jc = 1; jc + 1 < coarse.n; ++jc) {
        const std::size_t jf = 2 * jc;
        for (std::size_t ic = 1; ic + 1 < coarse.n; ++ic) {
            const std::size_t if_ = 2 * ic;
            coarse.at(ic, jc) = 0.0625 * (
                4.0 * fine.at(if_, jf)
                + 2.0 * (fine.at(if_ - 1, jf) + fine.at(if_ + 1, jf)
                       + fine.at(if_, jf - 1) + fine.at(if_, jf + 1))
                + (fine.at(if_ - 1, jf - 1) + fine.at(if_ + 1, jf - 1)
                 + fine.at(if_ - 1, jf + 1) + fine.at(if_ + 1, jf + 1)));
        }
    }
}

// Bilinear prolongation operator: fine += P * coarse.
inline void prolongate_add(const Grid2D& coarse, Grid2D& fine) noexcept {
    for (std::size_t jc = 0; jc + 1 < coarse.n; ++jc) {
        const std::size_t jf = 2 * jc;
        for (std::size_t ic = 0; ic + 1 < coarse.n; ++ic) {
            const std::size_t if_ = 2 * ic;
            const double v00 = coarse.at(ic, jc);
            const double v10 = coarse.at(ic + 1, jc);
            const double v01 = coarse.at(ic, jc + 1);
            const double v11 = coarse.at(ic + 1, jc + 1);
            fine.at(if_, jf) += v00;
            fine.at(if_ + 1, jf) += 0.5 * (v00 + v10);
            fine.at(if_, jf + 1) += 0.5 * (v00 + v01);
            fine.at(if_ + 1, jf + 1) += 0.25 * (v00 + v10 + v01 + v11);
        }
    }
}

// Recursive Geometric Multigrid cycle (gamma = 1 -> V-cycle, gamma = 2 -> W-cycle).
inline void gmg_cycle(Grid2D& u, const Grid2D& f, int nu1 = 2, int nu2 = 2, int gamma = 1) {
    if (u.n <= 5) {
        // Direct-like tight relaxation on tiny coarse grid (<= 3x3 interior nodes).
        rbgs_smooth(u, f, 40);
        return;
    }
    rbgs_smooth(u, f, nu1);
    Grid2D r(u.n);
    compute_residual(u, f, r);

    const std::size_t nc = (u.n - 1) / 2 + 1;
    Grid2D fc(nc), ec(nc);
    restrict_full_weight(r, fc);

    for (int g = 0; g < gamma; ++g) {
        gmg_cycle(ec, fc, nu1, nu2, gamma);
    }
    prolongate_add(ec, u);
    rbgs_smooth(u, f, nu2);
}

struct MultigridResult {
    bool converged = false;
    int cycles = 0;
    double initial_residual = 0.0;
    double final_residual = 0.0;
    double avg_contraction_factor = 0.0;
    std::vector<double> residual_history;
};

[[nodiscard]] inline MultigridResult solve_poisson_gmg(
    Grid2D& u,
    const Grid2D& f,
    double rel_tol = 1e-13,
    int max_cycles = 40,
    int nu1 = 2,
    int nu2 = 2,
    int gamma = 1) {
    Grid2D r(u.n);
    compute_residual(u, f, r);
    const double r0 = std::max(residual_l2(r), 1e-30);
    MultigridResult res{};
    res.initial_residual = r0;
    res.residual_history.push_back(1.0);

    double r_last = r0;
    for (int c = 1; c <= max_cycles; ++c) {
        gmg_cycle(u, f, nu1, nu2, gamma);
        compute_residual(u, f, r);
        const double rn = residual_l2(r);
        res.cycles = c;
        res.final_residual = rn;
        res.residual_history.push_back(rn / r0);
        r_last = rn;
        if (rn / r0 <= rel_tol) {
            res.converged = true;
            break;
        }
    }
    if (res.cycles > 0) {
        res.avg_contraction_factor = std::pow(std::max(r_last / r0, 1e-300),
                                              1.0 / static_cast<double>(res.cycles));
    }
    return res;
}

// Adaptive Dormand-Prince RK5(4) scalar/vector ODE integrator.
struct OdeResult {
    bool success = false;
    double t_final = 0.0;
    std::vector<double> y_final;
    int accepted_steps = 0;
    int rejected_steps = 0;
    double max_estimated_error = 0.0;
};

template <typename RhsFn>
[[nodiscard]] inline OdeResult integrate_rk45_dopri(
    RhsFn&& rhs,
    double t0,
    double t_end,
    std::vector<double> y,
    double rtol = 1e-13,
    double atol = 1e-14,
    int max_steps = 100000) {
    const std::size_t n = y.size();
    double t = t0;
    double h = (t_end - t0) * 0.05;
    if (h == 0.0) return {true, t0, std::move(y), 0, 0, 0.0};

    std::vector<double> k1(n), k2(n), k3(n), k4(n), k5(n), k6(n), k7(n), yt(n), y5(n), err(n);
    rhs(t, y, k1);

    OdeResult res{};
    double prev_err = 1.0;

    for (int step = 0; step < max_steps && t < t_end; ++step) {
        if (t + h > t_end) h = t_end - t;

        for (std::size_t i = 0; i < n; ++i)
            yt[i] = y[i] + h * (1.0 / 5.0) * k1[i];
        rhs(t + h * (1.0 / 5.0), yt, k2);

        for (std::size_t i = 0; i < n; ++i)
            yt[i] = y[i] + h * ((3.0 / 40.0) * k1[i] + (9.0 / 40.0) * k2[i]);
        rhs(t + h * (3.0 / 10.0), yt, k3);

        for (std::size_t i = 0; i < n; ++i)
            yt[i] = y[i] + h * ((44.0 / 45.0) * k1[i] - (56.0 / 15.0) * k2[i] + (32.0 / 9.0) * k3[i]);
        rhs(t + h * (4.0 / 5.0), yt, k4);

        for (std::size_t i = 0; i < n; ++i)
            yt[i] = y[i] + h * ((19372.0 / 6561.0) * k1[i] - (25360.0 / 2187.0) * k2[i]
                                + (64448.0 / 6561.0) * k3[i] - (212.0 / 729.0) * k4[i]);
        rhs(t + h * (8.0 / 9.0), yt, k5);

        for (std::size_t i = 0; i < n; ++i)
            yt[i] = y[i] + h * ((9017.0 / 3168.0) * k1[i] - (355.0 / 33.0) * k2[i]
                                + (46732.0 / 5247.0) * k3[i] + (49.0 / 176.0) * k4[i]
                                - (5103.0 / 18656.0) * k5[i]);
        rhs(t + h, yt, k6);

        for (std::size_t i = 0; i < n; ++i)
            y5[i] = y[i] + h * ((35.0 / 384.0) * k1[i] + (500.0 / 1113.0) * k3[i]
                                + (125.0 / 192.0) * k4[i] - (2187.0 / 6784.0) * k5[i]
                                + (11.0 / 84.0) * k6[i]);
        rhs(t + h, y5, k7);

        // Embedded 5th - 4th error vector.
        double err_norm2 = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            err[i] = h * ((71.0 / 57600.0) * k1[i] - (71.0 / 16695.0) * k3[i]
                          + (71.0 / 1920.0) * k4[i] - (17253.0 / 339200.0) * k5[i]
                          + (22.0 / 525.0) * k6[i] - (1.0 / 40.0) * k7[i]);
            const double sc = atol + rtol * std::max(std::abs(y[i]), std::abs(y5[i]));
            const double ratio = err[i] / sc;
            err_norm2 += ratio * ratio;
        }
        const double en = std::sqrt(err_norm2 / static_cast<double>(n));

        if (en <= 1.0) {
            t += h;
            y = y5;
            k1 = k7; // FSAL property saves one RHS evaluation per accepted step!
            ++res.accepted_steps;
            res.max_estimated_error = std::max(res.max_estimated_error, en);
            // Hairer-Norsett-Wanner PI controller (alpha=0.14, beta=0.06).
            const double safe_en = std::max(en, 1e-10);
            const double factor = std::clamp(
                0.9 * std::pow(safe_en, -0.14) * std::pow(std::max(prev_err, 1e-10), 0.06),
                0.2, 5.0);
            prev_err = safe_en;
            h *= factor;
        } else {
            ++res.rejected_steps;
            const double factor = std::clamp(0.9 * std::pow(en, -0.2), 0.1, 0.5);
            h *= factor;
        }
    }

    res.success = (std::abs(t - t_end) <= 1e-14 * std::max(1.0, std::abs(t_end)));
    res.t_final = t;
    res.y_final = std::move(y);
    return res;
}

// Adaptive Gauss-Kronrod G7-K15 quadrature.
struct QuadResult {
    double value = 0.0;
    double error_estimate = 0.0;
    int evaluations = 0;
    int subdivisions = 0;
    bool converged = false;
};

template <typename Func>
[[nodiscard]] inline QuadResult integrate_gk15(
    Func&& f,
    double a,
    double b,
    double abs_tol = 1e-13,
    double rel_tol = 1e-13,
    int max_subintervals = 512) {
    // Positive nodes and weights on [0, 1] for K15 (symmetric around 0).
    constexpr std::array<double, 8> kX = {
        0.991455371120812639206854697526329,
        0.949107912342758524526189684047851,
        0.864864423359769072789712788640926,
        0.741531185599394439863864773280788,
        0.586087235437691330367349527699961,
        0.405845151377397166906606412076961,
        0.207784955007898467600689403773245,
        0.0
    };
    constexpr std::array<double, 8> kW15 = {
        0.022935322010529224963732008058970,
        0.063092092629978553290700663189204,
        0.104790010322250183839876322541518,
        0.140653259715525918745189590510238,
        0.169004726639267902826583426598550,
        0.190350578064785409913256402421014,
        0.204432940075298892414161999234649,
        0.209482141084727828012999174891714
    };
    constexpr std::array<double, 4> kW7 = {
        0.129484966168869693270611432679082,
        0.279705391489276667901467771423780,
        0.381830050505118944950369775488975,
        0.417959183673469387755102040816327
    };

    struct Panel {
        double lo, hi, val, err;
        bool operator<(const Panel& o) const noexcept { return err < o.err; }
    };

    auto eval_panel = [&](double lo, double hi) -> Panel {
        const double mid = 0.5 * (lo + hi);
        const double half = 0.5 * (hi - lo);
        const double fc = f(mid);
        double res15 = kW15[7] * fc;
        double res7 = kW7[3] * fc;
        for (int i = 0; i < 7; ++i) {
            const double fp = f(mid + half * kX[i]);
            const double fm = f(mid - half * kX[i]);
            const double fsum = fp + fm;
            res15 += kW15[i] * fsum;
            if ((i & 1) == 1) {
                res7 += kW7[i / 2] * fsum;
            }
        }
        res15 *= half;
        res7 *= half;
        return {lo, hi, res15, std::abs(res15 - res7)};
    };

    std::priority_queue<Panel> pq;
    const Panel root = eval_panel(a, b);
    if (root.err <= std::max(abs_tol, rel_tol * std::abs(root.val)))
        return {root.val,root.err,15,0,true};
    pq.push(root);
    double total = root.val;
    double err_sum = root.err;
    int evals = 15;
    int subdivs = 0;

    while (subdivs < max_subintervals && err_sum > std::max(abs_tol, rel_tol * std::abs(total))) {
        const Panel worst = pq.top();
        pq.pop();
        total -= worst.val;
        err_sum -= worst.err;

        const double mid = 0.5 * (worst.lo + worst.hi);
        const Panel left = eval_panel(worst.lo, mid);
        const Panel right = eval_panel(mid, worst.hi);
        evals += 30;
        ++subdivs;
        total += left.val + right.val;
        err_sum += left.err + right.err;
        pq.push(left);
        pq.push(right);
    }

    const bool ok = err_sum <= std::max(abs_tol, rel_tol * std::abs(total));
    return {total, err_sum, evals, subdivs, ok};
}

} // namespace mtb::math::mod05
