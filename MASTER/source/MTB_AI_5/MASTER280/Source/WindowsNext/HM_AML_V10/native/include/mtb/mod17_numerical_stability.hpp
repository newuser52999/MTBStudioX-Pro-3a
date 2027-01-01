#pragma once
#include <array>
#include <stdexcept>
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 17: Numerical Stability and Condition Estimation
//
// Algorithms:
//   - Canonical Hilbert matrix generator (templated on double or dd)
//   - Exact LU factorization with partial pivoting + solve (double & dd)
//   - Higham/Hager 1-norm condition number estimator kappa_1(A) = ||A||_1 * ||A^-1||_1
//   - Normwise (Rigal-Gaches) & componentwise (Oettli-Prager / Skeel) backward errors
//   - Classic GS vs Modified GS vs MGS2 (reorthogonalized) orthogonality defect comparison
//   - Householder QR factorization (templated on double or dd)
//
// References:
//   - Higham (2002) Accuracy and Stability of Numerical Algorithms, 2nd Ed. (SIAM).
//   - Hager (1984) Condition Estimates (SIAM J. Sci. Stat. Comput. 5(2):311-316).
//   - Oettli & Prager (1964) Numer. Math. 6:405-409.

#include "mtb/core/scalar_traits.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace mtb::math::mod17 {

using core::ScalarTraits;

// Generate exact n x n Hilbert matrix H_ij = 1 / (i + j + 1) in scalar precision S.
template<class S,class Buffer> inline void fill_hilbert(Buffer& H,std::size_t n){
    using ST = core::ScalarTraits<S>;
    for(std::size_t i=0;i<n;++i)
        for(std::size_t j=0;j<n;++j)
            H[i*n+j]=ST::from(1.0)/ST::from(static_cast<double>(i+j+1));
}
template<class S> [[nodiscard]] inline std::vector<S> hilbert_matrix(std::size_t n){
    std::vector<S> H;
    if(n && n>H.max_size()/n) throw std::length_error("Hilbert dimensions");
    H.resize(n*n);
    fill_hilbert<S>(H,n);
    return H;
}
template<class S,std::size_t N> [[nodiscard]] inline std::array<S,N*N> hilbert_matrix(){
    static_assert(N==0 || N<=std::size_t(-1)/N);
    std::array<S,N*N> H{};
    fill_hilbert<S>(H,N);
    return H;
}

template <typename S>
struct LuFactor {
    std::size_t n = 0;
    std::vector<S> lu;
    std::vector<std::size_t> piv;
    bool singular = false;
};

template <typename S>
[[nodiscard]] inline LuFactor<S> lu_factor(const std::vector<S>& A, std::size_t n) {
    using ST = ScalarTraits<S>;
    LuFactor<S> f;
    f.n = n;
    f.lu = A;
    f.piv.resize(n);
    for (std::size_t i = 0; i < n; ++i) f.piv[i] = i;

    for (std::size_t k = 0; k < n; ++k) {
        std::size_t p = k;
        S best = ST::abs(f.lu[k * n + k]);
        for (std::size_t i = k + 1; i < n; ++i) {
            const S v = ST::abs(f.lu[i * n + k]);
            if (v > best) {
                best = v;
                p = i;
            }
        }
        if (best <= ST::from(0.0)) {
            f.singular = true;
            return f;
        }
        if (p != k) {
            std::swap(f.piv[k], f.piv[p]);
            for (std::size_t j = 0; j < n; ++j) std::swap(f.lu[k * n + j], f.lu[p * n + j]);
        }
        const S diag = f.lu[k * n + k];
        for (std::size_t i = k + 1; i < n; ++i) {
            const S m = f.lu[i * n + k] / diag;
            f.lu[i * n + k] = m;
            for (std::size_t j = k + 1; j < n; ++j) {
                f.lu[i * n + j] = f.lu[i * n + j] - m * f.lu[k * n + j];
            }
        }
    }
    return f;
}

template <typename S>
[[nodiscard]] inline std::vector<S> lu_solve(const LuFactor<S>& f, const std::vector<S>& b, bool transpose = false) {
    using ST = ScalarTraits<S>;
    const std::size_t n = f.n;
    std::vector<S> x(n, ST::from(0.0));
    if (!transpose) {
        for (std::size_t i = 0; i < n; ++i) x[i] = b[f.piv[i]];
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = 0; j < i; ++j)
                x[i] = x[i] - f.lu[i * n + j] * x[j];
        for (std::size_t i = n; i-- > 0;) {
            for (std::size_t j = i + 1; j < n; ++j) x[i] = x[i] - f.lu[i * n + j] * x[j];
            x[i] = x[i] / f.lu[i * n + i];
        }
    } else {
        std::vector<S> y = b;
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < i; ++j) y[i] = y[i] - f.lu[j * n + i] * y[j];
            y[i] = y[i] / f.lu[i * n + i];
        }
        for (std::size_t i = n; i-- > 0;)
            for (std::size_t j = i + 1; j < n; ++j)
                y[i] = y[i] - f.lu[j * n + i] * y[j];
        for (std::size_t i = 0; i < n; ++i) x[f.piv[i]] = y[i];
    }
    return x;
}

// Higham/Hager 1-norm condition estimator: kappa_1(A) = ||A||_1 * ||A^-1||_1
template <typename S>
[[nodiscard]] inline S estimate_cond1(const std::vector<S>& A, std::size_t n) {
    using ST = ScalarTraits<S>;
    if (n == 0) return ST::from(0.0);
    S norm_a = ST::from(0.0);
    for (std::size_t j = 0; j < n; ++j) {
        S col_sum = ST::from(0.0);
        for (std::size_t i = 0; i < n; ++i) col_sum = col_sum + ST::abs(A[i * n + j]);
        if (col_sum > norm_a) norm_a = col_sum;
    }
    auto f = lu_factor(A, n);
    if (f.singular) return ST::from(1e300);

    std::vector<S> v(n, ST::from(1.0) / ST::from(static_cast<double>(n)));
    S est = ST::from(0.0);
    for (int iter = 0; iter < 5; ++iter) {
        auto w = lu_solve(f, v, false);
        S s = ST::from(0.0);
        for (const auto& wi : w) s = s + ST::abs(wi);
        if (iter > 0 && s <= est) break;
        est = s;

        std::vector<S> xi(n);
        for (std::size_t i = 0; i < n; ++i) {
            xi[i] = (w[i] >= ST::from(0.0)) ? ST::from(1.0) : ST::from(-1.0);
        }
        auto z = lu_solve(f, xi, true);
        std::size_t best_idx = 0;
        S best_z = ST::abs(z[0]);
        for (std::size_t i = 1; i < n; ++i) {
            if (ST::abs(z[i]) > best_z) {
                best_z = ST::abs(z[i]);
                best_idx = i;
            }
        }
        S ztv = ST::from(0.0);
        for (std::size_t i = 0; i < n; ++i) ztv = ztv + z[i] * v[i];
        if (best_z <= ztv) break;
        v.assign(n, ST::from(0.0));
        v[best_idx] = ST::from(1.0);
    }
    return norm_a * est;
}

struct BackwardErrors {
    double normwise_eta = 0.0;
    double componentwise_omega = 0.0;
};

// Rigal-Gaches normwise & Oettli-Prager componentwise backward errors for A x = b.
[[nodiscard]] inline BackwardErrors compute_backward_errors(
    const std::vector<double>& A,
    const std::vector<double>& x,
    const std::vector<double>& b,
    std::size_t n) {
    double r_norm2 = 0.0, x_norm2 = 0.0, b_norm2 = 0.0, a_frob2 = 0.0;
    double omega = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        double ax = 0.0, abs_ax = 0.0;
        for (std::size_t j = 0; j < n; ++j) {
            const double aij = A[i * n + j];
            ax += aij * x[j];
            abs_ax += std::abs(aij) * std::abs(x[j]);
            a_frob2 += aij * aij;
        }
        const double ri = b[i] - ax;
        r_norm2 += ri * ri;
        x_norm2 += x[i] * x[i];
        b_norm2 += b[i] * b[i];
        const double den = abs_ax + std::abs(b[i]);
        if (den > 0.0) omega = std::max(omega, std::abs(ri) / den);
    }
    const double eta_den = std::sqrt(a_frob2) * std::sqrt(x_norm2) + std::sqrt(b_norm2);
    return {eta_den > 0.0 ? std::sqrt(r_norm2) / eta_den : 0.0, omega};
}

// Compute orthogonality defect ||Q^T Q - I||_F for column-stored m x n matrix Q (col-major vector of vectors).
template <typename S>
[[nodiscard]] inline S orthogonality_defect(const std::vector<std::vector<S>>& Q) {
    using ST = ScalarTraits<S>;
    const std::size_t n = Q.size();
    S err2 = ST::from(0.0);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            S dot = ST::from(0.0);
            for (std::size_t k = 0; k < Q[i].size(); ++k) dot = dot + Q[i][k] * Q[j][k];
            const S target = (i == j) ? ST::from(1.0) : ST::from(0.0);
            const S d = dot - target;
            err2 = err2 + d * d;
        }
    }
    return ST::sqrt(err2);
}

// Orthogonalize columns using mode: 0 = Classic GS (CGS), 1 = Modified GS (MGS), 2 = MGS2 (reorthogonalized).
template <typename S>
[[nodiscard]] inline std::vector<std::vector<S>> gram_schmidt(
    std::vector<std::vector<S>> cols,
    int mode) {
    using ST = ScalarTraits<S>;
    const std::size_t n = cols.size();
    if (n == 0) return cols;
    const std::size_t m = cols[0].size();
    auto dot = [m](const std::vector<S>& a, const std::vector<S>& b) {
        S s = ST::from(0.0);
        for (std::size_t i = 0; i < m; ++i) s = s + a[i] * b[i];
        return s;
    };
    auto norm = [&](const std::vector<S>& a) { return ST::sqrt(dot(a, a)); };

    for (std::size_t j = 0; j < n; ++j) {
        if (mode == 0) {
            const std::vector<S> orig = cols[j];
            for (std::size_t i = 0; i < j; ++i) {
                const S r = dot(cols[i], orig);
                for (std::size_t k = 0; k < m; ++k) cols[j][k] = cols[j][k] - r * cols[i][k];
            }
        } else {
            const int passes = (mode >= 2) ? 2 : 1;
            for (int p = 0; p < passes; ++p) {
                for (std::size_t i = 0; i < j; ++i) {
                    const S r = dot(cols[i], cols[j]);
                    for (std::size_t k = 0; k < m; ++k) cols[j][k] = cols[j][k] - r * cols[i][k];
                }
            }
        }
        const S nrm = norm(cols[j]);
        if (nrm > ST::from(0.0)) {
            const S inv = ST::from(1.0) / nrm;
            for (std::size_t k = 0; k < m; ++k) cols[j][k] = cols[j][k] * inv;
        }
    }
    return cols;
}

// Householder QR returning orthonormal Q (column list) and upper-triangular R (row-major n x n).
template <typename S>
inline void householder_qr(
    const std::vector<std::vector<S>>& A_cols,
    std::vector<std::vector<S>>& Q_cols,
    std::vector<S>& R) {
    using ST = ScalarTraits<S>;
    const std::size_t n = A_cols.size();
    const std::size_t m = A_cols[0].size();
    std::vector<std::vector<S>> A = A_cols;
    Q_cols.assign(n, std::vector<S>(m, ST::from(0.0)));
    R.assign(n * n, ST::from(0.0));

    // Full Q accumulator m x m stored as columns
    std::vector<std::vector<S>> Q_full(m, std::vector<S>(m, ST::from(0.0)));
    for (std::size_t i = 0; i < m; ++i) Q_full[i][i] = ST::from(1.0);

    for (std::size_t k = 0; k < n; ++k) {
        S norm_sq = ST::from(0.0);
        for (std::size_t i = k; i < m; ++i) norm_sq = norm_sq + A[k][i] * A[k][i];
        const S norm_x = ST::sqrt(norm_sq);
        if (norm_x <= ST::from(0.0)) continue;

        const S sgn = (A[k][k] >= ST::from(0.0)) ? ST::from(1.0) : ST::from(-1.0);
        std::vector<S> v(m - k, ST::from(0.0));
        v[0] = A[k][k] + sgn * norm_x;
        for (std::size_t i = k + 1; i < m; ++i) v[i - k] = A[k][i];

        S vtv = ST::from(0.0);
        for (const auto& vi : v) vtv = vtv + vi * vi;
        if (vtv <= ST::from(0.0)) continue;
        const S beta = ST::from(2.0) / vtv;

        // Apply H_k to A[:, k..n-1]
        for (std::size_t j = k; j < n; ++j) {
            S dot = ST::from(0.0);
            for (std::size_t i = k; i < m; ++i) dot = dot + v[i - k] * A[j][i];
            for (std::size_t i = k; i < m; ++i) A[j][i] = A[j][i] - beta * dot * v[i - k];
        }
        // Apply H_k to Q_full from the right: Q = Q * H_k
        for (std::size_t r = 0; r < m; ++r) {
            S dot = ST::from(0.0);
            for (std::size_t i = k; i < m; ++i) dot = dot + Q_full[i][r] * v[i - k];
            for (std::size_t i = k; i < m; ++i) Q_full[i][r] = Q_full[i][r] - beta * dot * v[i - k];
        }
    }
    for (std::size_t j = 0; j < n; ++j) {
        Q_cols[j] = Q_full[j];
        for (std::size_t i = 0; i <= j; ++i) R[i * n + j] = A[j][i];
    }
}

} // namespace mtb::math::mod17
