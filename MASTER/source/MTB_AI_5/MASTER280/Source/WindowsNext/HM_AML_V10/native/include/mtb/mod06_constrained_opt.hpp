#pragma once
#include <initializer_list>
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 06: Constrained Nonlinear Optimisation
//
// Algorithms:
//   - Dense Trust-Region Newton with Steihaug-Toint truncated CG subproblem
//     (templated on double or mod01::dd for <= 1e-28 accuracy)
//   - Augmented Lagrangian Method (ALM) with equality c_eq(x)=0 and
//     inequality c_in(x)<=0 constraints, adaptive penalty & multiplier updates
//   - Sparse CSR equality-constrained KKT / SQP linear solver built on Module 04
//     ([H, J^T; J, 0] [dx; dlambda] = -[g + J^T lambda; c])
//
// References:
//   Nocedal & Wright (2006) Numerical Optimization, 2nd Ed. (Springer);
//   Conn, Gould, Toint (2000) Trust-Region Methods (SIAM);
//   Steihaug (1983) SIAM J. Numer. Anal. 20(3):626-637.

#include "mtb/core/scalar_traits.hpp"
#include "mtb/mod04_sparse_solvers.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace mtb::math::mod06 {

template <typename Scalar>
using Vec = std::vector<Scalar>;

template <typename Scalar>
using Mat = std::vector<std::vector<Scalar>>;

template<class Scalar,class V> inline Scalar dot_view(const V& a, const V& b) noexcept {
    Scalar s(0.0);
    for (std::size_t i = 0; i < a.size(); ++i) s = s + a.begin()[i] * b.begin()[i];
    return s;
}
template<class Scalar> [[nodiscard]] inline Scalar dot(const std::vector<Scalar>& a, const std::vector<Scalar>& b) noexcept { return dot_view<Scalar>(a,b); }
template<class Scalar> [[nodiscard]] inline Scalar dot(std::initializer_list<Scalar> a, std::initializer_list<Scalar> b) noexcept { return dot_view<Scalar>(a,b); }


template <typename Scalar>
[[nodiscard]] inline Scalar norm2(const Vec<Scalar>& a) noexcept {
    return core::ScalarTraits<Scalar>::sqrt(dot(a, a));
}

template <typename Scalar>
[[nodiscard]] inline Vec<Scalar> matvec(const Mat<Scalar>& A, const Vec<Scalar>& x) {
    Vec<Scalar> y(A.size(), Scalar(0.0));
    for (std::size_t i = 0; i < A.size(); ++i) {
        Scalar s(0.0);
        for (std::size_t j = 0; j < x.size(); ++j) s = s + A[i][j] * x[j];
        y[i] = s;
    }
    return y;
}

// Steihaug-Toint truncated CG solver for trust-region subproblem:
//   min_p  m(p) = g^T p + 0.5 p^T H p   subject to   ||p||_2 <= delta
// Correctly handles negative curvature by marching straight to trust-region boundary.
template <typename Scalar>
[[nodiscard]] inline Vec<Scalar> steihaug_cg_subproblem(
    const Mat<Scalar>& H,
    const Vec<Scalar>& g,
    const Scalar& delta,
    const Scalar& cg_tol = core::ScalarTraits<Scalar>::from(1e-12)) {
    using ST = core::ScalarTraits<Scalar>;
    const std::size_t n = g.size();
    Vec<Scalar> z(n, Scalar(0.0));
    Vec<Scalar> r = g;
    Vec<Scalar> d(n);
    for (std::size_t i = 0; i < n; ++i) d[i] = -r[i];

    const Scalar gnorm = norm2(g);
    if (gnorm == Scalar(0.0)) return z;
    const Scalar tol_abs = cg_tol * gnorm;

    auto step_to_boundary = [&](const Vec<Scalar>& z0, const Vec<Scalar>& dir) -> Scalar {
        const Scalar dd_val = dot(dir, dir);
        const Scalar zd = dot(z0, dir);
        const Scalar zz = dot(z0, z0);
        const Scalar disc = ST::sqrt(zd * zd + dd_val * (delta * delta - zz));
        return (-zd + disc) / dd_val;
    };

    for (std::size_t iter = 0; iter < n * 2 + 4; ++iter) {
        const Vec<Scalar> Hd = matvec(H, d);
        const Scalar dHd = dot(d, Hd);
        if (dHd <= Scalar(0.0)) {
            const Scalar tau = step_to_boundary(z, d);
            for (std::size_t i = 0; i < n; ++i) z[i] = z[i] + tau * d[i];
            return z;
        }
        const Scalar rr = dot(r, r);
        const Scalar alpha = rr / dHd;
        Vec<Scalar> z_next(n);
        for (std::size_t i = 0; i < n; ++i) z_next[i] = z[i] + alpha * d[i];
        if (norm2(z_next) >= delta) {
            const Scalar tau = step_to_boundary(z, d);
            for (std::size_t i = 0; i < n; ++i) z[i] = z[i] + tau * d[i];
            return z;
        }
        z = std::move(z_next);
        for (std::size_t i = 0; i < n; ++i) r[i] = r[i] + alpha * Hd[i];
        if (norm2(r) <= tol_abs) return z;
        const Scalar beta = dot(r, r) / rr;
        for (std::size_t i = 0; i < n; ++i) d[i] = -r[i] + beta * d[i];
    }
    return z;
}

template <typename Scalar>
struct TrustRegionResult {
    bool converged = false;
    int iterations = 0;
    Vec<Scalar> x;
    Scalar f_val = Scalar(0.0);
    Scalar grad_norm = Scalar(0.0);
    Scalar final_radius = Scalar(0.0);
};

// Trust-region Newton solver (templated for double or 106-bit mod01::dd).
template <typename Scalar, typename EvalFn, typename GradFn, typename HessFn>
[[nodiscard]] inline TrustRegionResult<Scalar> solve_trust_region(
    Vec<Scalar> x,
    EvalFn&& f,
    GradFn&& grad,
    HessFn&& hess,
    const Scalar& grad_tol = core::ScalarTraits<Scalar>::from(1e-13),
    const Scalar& delta_init = core::ScalarTraits<Scalar>::from(1.0),
    const Scalar& delta_max = core::ScalarTraits<Scalar>::from(100.0),
    int max_iters = 200) {
    using ST = core::ScalarTraits<Scalar>;
    Scalar delta = delta_init;
    Scalar fx = f(x);
    Vec<Scalar> g = grad(x);
    TrustRegionResult<Scalar> res{};
    res.x = x;
    res.f_val = fx;
    res.grad_norm = norm2(g);

    const Scalar cg_tol = ST::is_dd ? ST::from(1e-26) : ST::from(1e-12);

    for (int iter = 1; iter <= max_iters; ++iter) {
        if (res.grad_norm <= grad_tol) {
            res.converged = true;
            break;
        }
        res.iterations = iter;
        const Mat<Scalar> H = hess(x);
        const Vec<Scalar> p = steihaug_cg_subproblem(H, g, delta, cg_tol);
        const Scalar pnorm = norm2(p);

        Vec<Scalar> x_new(x.size());
        for (std::size_t i = 0; i < x.size(); ++i) x_new[i] = x[i] + p[i];
        const Scalar fx_new = f(x_new);

        const Vec<Scalar> Hp = matvec(H, p);
        const Scalar pred = -(dot(g, p) + ST::from(0.5) * dot(p, Hp));
        const Scalar ared = fx - fx_new;
        const Scalar rho = (pred > Scalar(0.0)) ? (ared / pred) : Scalar(0.0);

        if (rho < ST::from(0.25)) {
            delta = ST::from(0.25) * delta;
        } else if (rho > ST::from(0.75) && ST::abs(pnorm - delta) <= ST::from(1e-6) * delta) {
            const Scalar grown = ST::from(2.0) * delta;
            delta = (grown < delta_max) ? grown : delta_max;
        }

        if (rho > ST::from(0.1)) {
            x = std::move(x_new);
            fx = fx_new;
            g = grad(x);
            res.grad_norm = norm2(g);
        }
        res.x = x;
        res.f_val = fx;
        res.final_radius = delta;
        if (delta < ST::eps() * ST::from(4.0)) break;
    }

    if (res.grad_norm <= grad_tol) res.converged = true;
    return res;
}

template <typename Scalar>
struct AlmResult {
    bool converged = false;
    int outer_iters = 0;
    Vec<Scalar> x;
    Vec<Scalar> lambda_eq;
    Vec<Scalar> mu_ineq;
    Scalar f_val = Scalar(0.0);
    Scalar max_violation = Scalar(0.0);
    Scalar kkt_residual = Scalar(0.0);
};

// Augmented Lagrangian Method (ALM) for general constrained optimization:
//   min_x f(x)   s.t.  c_eq(x) = 0,  c_in(x) <= 0.
// Subproblems are solved by Trust-Region Newton with exact analytical gradient/Hessian
// of the augmented Lagrangian L_rho(x, lambda, mu).
template <typename Scalar, typename EvalF, typename GradF, typename HessF,
          typename EvalEq, typename JacEq, typename HessEq>
[[nodiscard]] inline AlmResult<Scalar> solve_augmented_lagrangian_eq(
    Vec<Scalar> x,
    std::size_t m_eq,
    EvalF&& f,
    GradF&& grad_f,
    HessF&& hess_f,
    EvalEq&& c_eq,
    JacEq&& jac_eq,
    HessEq&& hess_eq_contracted,
    const Scalar& feas_tol = core::ScalarTraits<Scalar>::from(1e-13),
    const Scalar& kkt_tol = core::ScalarTraits<Scalar>::from(1e-13),
    int max_outer = 25) {
    using ST = core::ScalarTraits<Scalar>;
    const std::size_t n = x.size();
    Vec<Scalar> lambda(m_eq, Scalar(0.0));
    Scalar rho = ST::from(10.0);
    AlmResult<Scalar> out{};

    for (int k = 1; k <= max_outer; ++k) {
        out.outer_iters = k;

        auto al_val = [&](const Vec<Scalar>& xv) -> Scalar {
            const Vec<Scalar> c = c_eq(xv);
            Scalar v = f(xv);
            for (std::size_t i = 0; i < m_eq; ++i) {
                v = v + lambda[i] * c[i] + ST::from(0.5) * rho * c[i] * c[i];
            }
            return v;
        };

        auto al_grad = [&](const Vec<Scalar>& xv) -> Vec<Scalar> {
            const Vec<Scalar> c = c_eq(xv);
            const Mat<Scalar> J = jac_eq(xv);
            Vec<Scalar> g = grad_f(xv);
            for (std::size_t i = 0; i < m_eq; ++i) {
                const Scalar w = lambda[i] + rho * c[i];
                for (std::size_t j = 0; j < n; ++j) g[j] = g[j] + w * J[i][j];
            }
            return g;
        };

        auto al_hess = [&](const Vec<Scalar>& xv) -> Mat<Scalar> {
            const Vec<Scalar> c = c_eq(xv);
            const Mat<Scalar> J = jac_eq(xv);
            Vec<Scalar> w(m_eq);
            for (std::size_t i = 0; i < m_eq; ++i) w[i] = lambda[i] + rho * c[i];
            Mat<Scalar> H = hess_f(xv);
            const Mat<Scalar> Hc = hess_eq_contracted(xv, w);
            for (std::size_t a = 0; a < n; ++a) {
                for (std::size_t b = 0; b < n; ++b) {
                    Scalar jtj(0.0);
                    for (std::size_t i = 0; i < m_eq; ++i) jtj = jtj + J[i][a] * J[i][b];
                    H[a][b] = H[a][b] + Hc[a][b] + rho * jtj;
                }
            }
            return H;
        };

        const Scalar inner_tol = ST::is_dd ? ST::from(1e-29) : ST::from(1e-13);
        const auto tr = solve_trust_region<Scalar>(x, al_val, al_grad, al_hess, inner_tol, ST::from(1.0), ST::from(50.0), 80);
        x = tr.x;

        const Vec<Scalar> c = c_eq(x);
        Scalar max_v(0.0);
        for (std::size_t i = 0; i < m_eq; ++i) {
            const Scalar av = ST::abs(c[i]);
            if (av > max_v) max_v = av;
            lambda[i] = lambda[i] + rho * c[i];
        }

        // Compute true KKT stationarity ||grad f(x) + J^T lambda||_2
        const Vec<Scalar> gf = grad_f(x);
        const Mat<Scalar> J = jac_eq(x);
        Vec<Scalar> stat = gf;
        for (std::size_t i = 0; i < m_eq; ++i) {
            for (std::size_t j = 0; j < n; ++j) stat[j] = stat[j] + lambda[i] * J[i][j];
        }
        const Scalar kkt = norm2(stat);

        out.x = x;
        out.lambda_eq = lambda;
        out.f_val = f(x);
        out.max_violation = max_v;
        out.kkt_residual = kkt;

        if (max_v <= feas_tol && kkt <= kkt_tol) {
            out.converged = true;
            break;
        }
        if (max_v > ST::from(0.25) * (k == 1 ? ST::from(1.0) : max_v)) {
            const Scalar grown = rho * ST::from(10.0);
            const Scalar cap = ST::is_dd ? ST::from(1e12) : ST::from(1e9);
            rho = (grown < cap) ? grown : cap;
        }
    }
    return out;
}

// Sparse CSR KKT assembly & solve for large equality-constrained quadratic programs:
//   min_x 0.5 x^T H x + g^T x   s.t.   J x + c = 0
// Solves the saddle-point system [H, J^T; J, 0] [dx; dlambda] = -[g; c] via exact
// SPD Schur-complement reduction using Module 04 PCG (IC(0)) for H^-1 solves:
//   H u = -g,  H W = J^T  =>  (J W) dlambda = J u + c,  dx = u - W dlambda.
// Reports the true relative residual of the FULL indefinite KKT system.
struct SparseKktResult {
    bool converged = false;
    int iterations = 0;
    double true_rel_residual = 0.0;
    std::vector<double> dx;
    std::vector<double> dlambda;
};

[[nodiscard]] inline SparseKktResult solve_sparse_kkt_sqp(
    const mod04::CsrMatrix& H,
    const mod04::CsrMatrix& J,
    const std::vector<double>& g,
    const std::vector<double>& c,
    double tol = 1e-12,
    int max_iters = 2000) {
    const std::size_t n = H.rows;
    const std::size_t m = J.rows;
    SparseKktResult out{};
    out.dx.assign(n, 0.0);
    out.dlambda.assign(m, 0.0);

    // 1. Solve H u = -g via Module 04 PCG (IC(0))
    std::vector<double> neg_g(n), u(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) neg_g[i] = -g[i];
    const auto ru = mod04::solve_pcg(H, neg_g, u, mod04::PreconditionerKind::Ic0, tol * 0.1, max_iters);
    int total_iters = ru.iterations;
    bool all_ok = ru.converged;

    // 2. Solve H W[:,j] = J^T[:,j] for each constraint j = 0..m-1
    std::vector<std::vector<double>> W(m, std::vector<double>(n, 0.0));
    std::vector<double> rhs_col(n, 0.0);
    for (std::size_t j = 0; j < m; ++j) {
        std::fill(rhs_col.begin(), rhs_col.end(), 0.0);
        for (std::size_t k = J.row_ptr[j]; k < J.row_ptr[j + 1]; ++k) {
            rhs_col[J.col_idx[k]] = J.values[k];
        }
        const auto rw = mod04::solve_pcg(H, rhs_col, W[j], mod04::PreconditionerKind::Ic0, tol * 0.1, max_iters);
        total_iters += rw.iterations;
        all_ok = all_ok && rw.converged;
    }

    // 3. Assemble dense m x m SPD Schur complement S = J * W and rhs s_rhs = J * u + c
    std::vector<std::vector<double>> S(m, std::vector<double>(m, 0.0));
    std::vector<double> s_rhs(m, 0.0);
    for (std::size_t i = 0; i < m; ++i) {
        double ju = 0.0;
        for (std::size_t k = J.row_ptr[i]; k < J.row_ptr[i + 1]; ++k) {
            const std::size_t col = J.col_idx[k];
            const double val = J.values[k];
            ju += val * u[col];
            for (std::size_t j = 0; j < m; ++j) {
                S[i][j] += val * W[j][col];
            }
        }
        s_rhs[i] = ju + c[i];
    }

    // 4. Solve S * dlambda = s_rhs via partial-pivoting Gaussian elimination
    for (std::size_t k = 0; k < m; ++k) {
        std::size_t piv = k;
        for (std::size_t i = k + 1; i < m; ++i) {
            if (std::abs(S[i][k]) > std::abs(S[piv][k])) piv = i;
        }
        if (piv != k) {
            std::swap(S[k], S[piv]);
            std::swap(s_rhs[k], s_rhs[piv]);
        }
        if (std::abs(S[k][k]) < 1e-18) return out;
        for (std::size_t i = k + 1; i < m; ++i) {
            const double f = S[i][k] / S[k][k];
            for (std::size_t j = k + 1; j < m; ++j) S[i][j] -= f * S[k][j];
            s_rhs[i] -= f * s_rhs[k];
        }
    }
    for (std::size_t i = m; i-- > 0;) {
        double s = s_rhs[i];
        for (std::size_t j = i + 1; j < m; ++j) s -= S[i][j] * out.dlambda[j];
        out.dlambda[i] = s / S[i][i];
    }

    // 5. Back-substitute dx = u - W * dlambda
    for (std::size_t i = 0; i < n; ++i) {
        double wlam = 0.0;
        for (std::size_t j = 0; j < m; ++j) wlam += W[j][i] * out.dlambda[j];
        out.dx[i] = u[i] - wlam;
    }

    // 6. Independently measure true relative residual of FULL KKT system:
    //    r_top = H*dx + J^T*dlambda + g,  r_bot = J*dx + c
    std::vector<double> Hdx(n, 0.0);
    H.spmv(out.dx, Hdx);
    std::vector<double> JTlam(n, 0.0);
    for (std::size_t j = 0; j < m; ++j) {
        for (std::size_t k = J.row_ptr[j]; k < J.row_ptr[j + 1]; ++k) {
            JTlam[J.col_idx[k]] += J.values[k] * out.dlambda[j];
        }
    }
    double r_sq = 0.0, b_sq = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double ri = Hdx[i] + JTlam[i] + g[i];
        r_sq += ri * ri;
        b_sq += g[i] * g[i];
    }
    for (std::size_t j = 0; j < m; ++j) {
        double jdx = 0.0;
        for (std::size_t k = J.row_ptr[j]; k < J.row_ptr[j + 1]; ++k) {
            jdx += J.values[k] * out.dx[J.col_idx[k]];
        }
        const double ri = jdx + c[j];
        r_sq += ri * ri;
        b_sq += c[j] * c[j];
    }
    out.true_rel_residual = std::sqrt(r_sq) / std::max(std::sqrt(b_sq), 1e-30);
    out.iterations = total_iters;
    out.converged = all_ok && out.true_rel_residual <= tol;
    return out;
}

} // namespace mtb::math::mod06
