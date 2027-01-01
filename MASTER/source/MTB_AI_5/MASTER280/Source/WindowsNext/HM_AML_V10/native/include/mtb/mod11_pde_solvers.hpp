#pragma once
#include <utility>
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 11: Advanced Partial Differential Equation (PDE) Solvers
//
// Algorithms:
//   - 1D Crank-Nicolson implicit diffusion solver (exact Thomas tridiagonal solve)
//     templated on double or mod01::dd (~106-bit)
//   - 2D Peaceman-Rachford ADI Crank-Nicolson diffusion solver (unconditionally stable)
//   - 1D Finite-Volume Rusanov / Local Lax-Friedrichs hyperbolic solver for inviscid Burgers' equation
//   - 2D Screened Poisson / Helmholtz solver (k^2 I - Delta) u = f via Module 04 CSR PCG + IC(0)
//
// References:
//   - Crank & Nicolson (1947) Proc. Cambridge Philos. Soc. 43:50-67.
//   - Peaceman & Rachford (1955) J. SIAM 3(1):28-41.
//   - LeVeque (2002) Finite Volume Methods for Hyperbolic Problems (Cambridge).
//   - Saad (2003) Iterative Methods for Sparse Linear Systems, 2nd Ed. (SIAM).

#include "mtb/core/scalar_traits.hpp"
#include "mtb/mod04_sparse_solvers.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace mtb::math::mod11 {

using core::ScalarTraits;

// Exact Thomas tridiagonal solver for strictly diagonally dominant system:
//   sub[i] * x[i-1] + diag[i] * x[i] + sup[i] * x[i+1] = rhs[i], i = 0..n-1.
// Caller passes sub (size n, sub[0] unused), diag (size n), sup (size n, sup[n-1] unused).
template <typename S>
[[nodiscard]] inline std::vector<S> solve_tridiagonal(
    const std::vector<S>& sub,
    const std::vector<S>& diag,
    const std::vector<S>& sup,
    const std::vector<S>& rhs) {
    using ST = ScalarTraits<S>;
    const std::size_t n = diag.size();
    std::vector<S> c_star(n, ST::from(0.0));
    std::vector<S> d_star(n, ST::from(0.0));
    std::vector<S> x(n, ST::from(0.0));
    if (n == 0) return x;

    S denom = diag[0];
    if (n > 1) c_star[0] = sup[0] / denom;
    d_star[0] = rhs[0] / denom;

    for (std::size_t i = 1; i < n; ++i) {
        denom = diag[i] - sub[i] * c_star[i - 1];
        if (i + 1 < n) c_star[i] = sup[i] / denom;
        d_star[i] = (rhs[i] - sub[i] * d_star[i - 1]) / denom;
    }

    x[n - 1] = d_star[n - 1];
    for (std::size_t i = n - 1; i-- > 0;) {
        x[i] = d_star[i] - c_star[i] * x[i + 1];
    }
    return x;
}

// Shared one-interior-node Crank-Nicolson update, preserving operation order.
template <typename S>
[[nodiscard]] inline S heat_single_interior_step(
    S left, S middle, S right, S half_r, S center, S diag) {
    const S rhs = half_r * left + center * middle + half_r * right;
    return rhs / diag;
}

template <typename S>
struct Heat1DResult {
    std::vector<S> u;          // Interior + boundary nodes, size nx (u[0]=u[nx-1]=0)
    S dx;
    S dt;
    S fourier_r;               // nu * dt / dx^2
    std::size_t steps = 0;
};

// 1D Crank-Nicolson diffusion solver on [0, L] with homogeneous Dirichlet BCs:
//   (I - (r/2) D_xx) u^{n+1} = (I + (r/2) D_xx) u^n, r = nu * dt / dx^2.
// Unconditionally stable, 2nd-order in both space and time.
template <typename S>
[[nodiscard]] inline Heat1DResult<S> solve_heat_1d_crank_nicolson(
    std::vector<S> u0,
    S L,
    S nu,
    S dt,
    std::size_t steps) {
    using ST = ScalarTraits<S>;
    const std::size_t nx = u0.size();
    Heat1DResult<S> res;
    res.u = std::move(u0);
    res.dt = dt;
    res.steps = steps;
    if (nx < 3) return res;

    const S dx = L / ST::from(static_cast<double>(nx - 1));
    const S r = nu * dt / (dx * dx);
    res.dx = dx;
    res.fourier_r = r;

    const std::size_t m = nx - 2; // Interior unknowns
    const S half_r = r * ST::from(0.5);
    if (m==1) {
        const S diag=ST::from(1.0)+r, center=ST::from(1.0)-r;
        for(std::size_t s=0;s<steps;++s){
            res.u[1]=heat_single_interior_step(res.u[0], res.u[1], res.u[2],
                                                half_r, center, diag);
            res.u[0]=res.u[2]=ST::from(0.0);
        }
        return res;
    }
    std::vector<S> sub(m, -half_r);
    std::vector<S> diag(m, ST::from(1.0) + r);
    std::vector<S> sup(m, -half_r);
    sub[0] = ST::from(0.0);
    sup[m - 1] = ST::from(0.0);

    std::vector<S> rhs(m, ST::from(0.0));
    const S one_minus_r = ST::from(1.0) - r;

    for (std::size_t s = 0; s < steps; ++s) {
        for (std::size_t i = 0; i < m; ++i) {
            const std::size_t g = i + 1;
            rhs[i] = half_r * res.u[g - 1] + one_minus_r * res.u[g] + half_r * res.u[g + 1];
        }
        auto next_int = solve_tridiagonal(sub, diag, sup, rhs);
        res.u[0] = ST::from(0.0);
        res.u[nx - 1] = ST::from(0.0);
        for (std::size_t i = 0; i < m; ++i) res.u[i + 1] = next_int[i];
    }
    return res;
}

// 2D Peaceman-Rachford Alternating Direction Implicit (ADI) solver on [0, Lx] x [0, Ly]
// with homogeneous Dirichlet boundary conditions.
// Unconditionally stable, O(dt^2 + dx^2 + dy^2), O(nx * ny) work per step.
template <typename S>
struct Heat2DResult {
    std::vector<S> u; // Row-major size nx * ny (index iy * nx + ix)
    std::size_t nx = 0;
    std::size_t ny = 0;
    S max_energy_ratio = ScalarTraits<S>::from(1.0);
};

template <typename S>
[[nodiscard]] inline Heat2DResult<S> solve_heat_2d_adi(
    const std::vector<S>& u0,
    std::size_t nx,
    std::size_t ny,
    S Lx,
    S Ly,
    S nu,
    S dt,
    std::size_t steps) {
    using ST = ScalarTraits<S>;
    Heat2DResult<S> res;
    res.u = u0;
    res.nx = nx;
    res.ny = ny;
    if (nx < 3 || ny < 3 || u0.size() != nx * ny) return res;

    const S dx = Lx / ST::from(static_cast<double>(nx - 1));
    const S dy = Ly / ST::from(static_cast<double>(ny - 1));
    const S rx = nu * dt * ST::from(0.5) / (dx * dx);
    const S ry = nu * dt * ST::from(0.5) / (dy * dy);

    const std::size_t mx = nx - 2;
    const std::size_t my = ny - 2;

    std::vector<S> sub_x(mx, -rx), diag_x(mx, ST::from(1.0) + ST::from(2.0) * rx), sup_x(mx, -rx);
    sub_x[0] = ST::from(0.0);
    sup_x[mx - 1] = ST::from(0.0);

    std::vector<S> sub_y(my, -ry), diag_y(my, ST::from(1.0) + ST::from(2.0) * ry), sup_y(my, -ry);
    sub_y[0] = ST::from(0.0);
    sup_y[my - 1] = ST::from(0.0);

    std::vector<S> u_half(nx * ny, ST::from(0.0));
    std::vector<S> rhs_x(mx, ST::from(0.0));
    std::vector<S> rhs_y(my, ST::from(0.0));

    auto l2_sq = [](const std::vector<S>& v) {
        S s = ST::from(0.0);
        for (const auto& x : v) s = s + x * x;
        return s;
    };
    const S e0 = l2_sq(res.u);
    S max_ratio = ST::from(1.0);

    for (std::size_t s = 0; s < steps; ++s) {
        // Half-step 1: implicit in x, explicit in y
        for (std::size_t j = 1; j < ny - 1; ++j) {
            for (std::size_t i = 0; i < mx; ++i) {
                const std::size_t gi = i + 1;
                const S u_c = res.u[j * nx + gi];
                const S u_d = res.u[(j - 1) * nx + gi];
                const S u_u = res.u[(j + 1) * nx + gi];
                rhs_x[i] = u_c + ry * (u_d - ST::from(2.0) * u_c + u_u);
            }
            auto sol = solve_tridiagonal(sub_x, diag_x, sup_x, rhs_x);
            for (std::size_t i = 0; i < mx; ++i) u_half[j * nx + (i + 1)] = sol[i];
        }

        // Half-step 2: implicit in y, explicit in x
        for (std::size_t i = 1; i < nx - 1; ++i) {
            for (std::size_t j = 0; j < my; ++j) {
                const std::size_t gj = j + 1;
                const S u_c = u_half[gj * nx + i];
                const S u_l = u_half[gj * nx + (i - 1)];
                const S u_r = u_half[gj * nx + (i + 1)];
                rhs_y[j] = u_c + rx * (u_l - ST::from(2.0) * u_c + u_r);
            }
            auto sol = solve_tridiagonal(sub_y, diag_y, sup_y, rhs_y);
            for (std::size_t j = 0; j < my; ++j) res.u[(j + 1) * nx + i] = sol[j];
        }

        if (e0 > ST::from(0.0)) {
            const S r = l2_sq(res.u) / e0;
            if (r > max_ratio) max_ratio = r;
        }
    }
    res.max_energy_ratio = max_ratio;
    return res;
}

// 1D Finite-Volume Rusanov (Local Lax-Friedrichs) solver for inviscid Burgers' equation:
//   u_t + d/dx (0.5 * u^2) = 0 with periodic boundary conditions.
// Strictly conservative: sum(u) * dx is invariant to machine precision.
struct BurgersResult {
    std::vector<double> u;
    double mass_drift = 0.0;
    double max_cfl = 0.0;
    double tv_initial = 0.0;
    double tv_final = 0.0; // Total variation must not increase (TVD property)
    std::size_t steps = 0;
};

[[nodiscard]] inline BurgersResult solve_burgers_1d_rusanov(
    const std::vector<double>& u0,
    double L,
    double t_end,
    double cfl_target = 0.45) {
    const std::size_t n = u0.size();
    BurgersResult res;
    res.u = u0;
    if (n < 4) return res;

    const double dx = L / static_cast<double>(n);
    auto total_mass = [&](const std::vector<double>& v) {
        double s = 0.0;
        for (double x : v) s += x;
        return s * dx;
    };
    auto total_var = [&](const std::vector<double>& v) {
        double tv = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            tv += std::abs(v[(i + 1) % n] - v[i]);
        }
        return tv;
    };

    const double m0 = total_mass(res.u);
    res.tv_initial = total_var(res.u);
    std::vector<double> flux(n, 0.0);
    std::vector<double> u_next(n, 0.0);

    double t = 0.0;
    std::size_t steps = 0;
    while (t < t_end && steps < 200000) {
        double max_a = 1e-12;
        for (double x : res.u) max_a = std::max(max_a, std::abs(x));
        double dt = cfl_target * dx / max_a;
        if (t + dt > t_end) dt = t_end - t;
        res.max_cfl = std::max(res.max_cfl, max_a * dt / dx);

        // Rusanov numerical flux at interface i + 1/2
        for (std::size_t i = 0; i < n; ++i) {
            const double ul = res.u[i];
            const double ur = res.u[(i + 1) % n];
            const double fl = 0.5 * ul * ul;
            const double fr = 0.5 * ur * ur;
            const double a = std::max(std::abs(ul), std::abs(ur));
            flux[i] = 0.5 * (fl + fr) - 0.5 * a * (ur - ul);
        }
        for (std::size_t i = 0; i < n; ++i) {
            const double f_prev = flux[(i + n - 1) % n];
            u_next[i] = res.u[i] - (dt / dx) * (flux[i] - f_prev);
        }
        res.u.swap(u_next);
        t += dt;
        ++steps;
    }

    res.steps = steps;
    res.mass_drift = std::abs(total_mass(res.u) - m0);
    res.tv_final = total_var(res.u);
    return res;
}

// 2D Screened Poisson / Helmholtz solver:
//   (k^2 I - Delta_h) u = f on unit square (0,1)^2 with zero Dirichlet boundary.
// Uses Module 04 CSR PCG with IC(0) preconditioning.
struct Helmholtz2DResult {
    std::vector<double> u; // Interior size (nx-2) * (ny-2)
    double rel_residual = 0.0;
    std::size_t iterations = 0;
    bool converged = false;
};

[[nodiscard]] inline Helmholtz2DResult solve_helmholtz_2d_pcg(
    std::size_t interior_n,
    double k_sq,
    const std::vector<double>& rhs,
    double tol = 1e-13,
    std::size_t max_iters = 500) {
    const std::size_t m = interior_n;
    const std::size_t N = m * m;
    const double h = 1.0 / static_cast<double>(m + 1);
    const double inv_h2 = 1.0 / (h * h);

    std::vector<std::size_t> row_ptr(N + 1, 0);
    std::vector<std::size_t> col_idx;
    std::vector<double> values;
    col_idx.reserve(N * 5);
    values.reserve(N * 5);

    auto idx = [m](std::size_t i, std::size_t j) { return j * m + i; };
    for (std::size_t j = 0; j < m; ++j) {
        for (std::size_t i = 0; i < m; ++i) {
            const std::size_t row = idx(i, j);
            row_ptr[row] = values.size();
            if (j > 0) {
                col_idx.push_back(idx(i, j - 1));
                values.push_back(-inv_h2);
            }
            if (i > 0) {
                col_idx.push_back(idx(i - 1, j));
                values.push_back(-inv_h2);
            }
            col_idx.push_back(row);
            values.push_back(4.0 * inv_h2 + k_sq);
            if (i + 1 < m) {
                col_idx.push_back(idx(i + 1, j));
                values.push_back(-inv_h2);
            }
            if (j + 1 < m) {
                col_idx.push_back(idx(i, j + 1));
                values.push_back(-inv_h2);
            }
        }
    }
    row_ptr[N] = values.size();

    mod04::CsrMatrix A{N, N, std::move(row_ptr), std::move(col_idx), std::move(values)};
    std::vector<double> x(N, 0.0);
    auto sr = mod04::solve_pcg(A, rhs, x, mod04::PreconditionerKind::Ic0, tol, static_cast<int>(max_iters));
    return Helmholtz2DResult{std::move(x), sr.rel_residual, static_cast<std::size_t>(sr.iterations), sr.converged};
}

} // namespace mtb::math::mod11
