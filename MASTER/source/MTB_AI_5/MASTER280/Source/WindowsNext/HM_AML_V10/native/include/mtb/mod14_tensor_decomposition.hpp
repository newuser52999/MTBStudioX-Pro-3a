#pragma once
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 14: Tensor Decomposition and Compression
//
// Algorithms:
//   - Dense Order-3 Tensor container with mode-n unfolding and Frobenius norm
//   - One-sided cyclic Jacobi SVD (templated on double or dd for ~106-bit accuracy)
//   - Higher-Order SVD (HOSVD / Tucker decomposition) with quasi-optimal error bound
//   - CP / CANDECOMP-PARAFAC decomposition via Alternating Least Squares (CP-ALS)
//   - Tensor Train (TT-SVD) sequential low-rank compression
//
// References:
//   - Kolda & Bader (2009) Tensor Decompositions and Applications (SIAM Rev. 51(3):455-500).
//   - De Lathauwer, De Moor & Vandewalle (2000) Multilinear SVD (SIAM J. Matrix Anal. 21(4)).
//   - Oseledets (2011) Tensor-Train Decomposition (SIAM J. Sci. Comput. 33(5):2295-2317).

#include "mtb/core/scalar_traits.hpp"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <array>
#include <cmath>
#include <vector>

namespace mtb::math::mod14 {

using core::ScalarTraits;

namespace detail {
// Internal helper for nonzero entries only.
inline std::array<double,2> dense_pair(double a,double b,double c,double d,double scale) noexcept {
    // As in LAPACK DLARTG, avoid scaling only within a safe exponent band.
    // Each product is a multiple of 2^-616 (two 53-bit significands)
    // and at most 2^512. Even a nonzero determinant of one such unit
    // divided by a norm <= 2^257 stays normal in binary64.
    auto largest_value=[](double u,double v,double r,double t) noexcept {
        return (std::hypot(u+t,v-r)+std::hypot(u-t,v+r))*0.5;
    };
    auto determinant=[](double u,double v,double r,double t) noexcept {
        const double q=v*r;
        return std::fma(u,t,-q)+std::fma(-v,r,q);
    };
    int e=0,ea,eb,ec,ed;
    double largest;
    if(scale<=0x1p256 && scale>=0x1p-256){
        largest=largest_value(a,b,c,d);
        if((std::min)({std::abs(a),std::abs(b),std::abs(c),std::abs(d)})>=0x1p-256){
            return {largest,(std::min)(largest,std::abs(determinant(a,b,c,d))/largest)};
        }
    }else{
        // Scale the norm when even the largest entry is tiny or huge.
        std::frexp(scale,&e);
        auto norm=[e](double t){return std::scalbn(t,-e);};
        largest=largest_value(norm(a),norm(b),norm(c),norm(d));
    }
    // Retain separate product exponents for highly unequal columns.
    const double ma=std::frexp(a,&ea),mb=std::frexp(b,&eb),
                 mc=std::frexp(c,&ec),md=std::frexp(d,&ed);
    const int p=(std::max)(ea+ed,eb+ec);
    const double left=std::scalbn(ma,ea+ed-p),right=std::scalbn(mb,eb+ec-p);
    const double det=determinant(left,right,mc,md);
    const double hi=e==0?largest:std::scalbn(largest,e);
    return {hi,(std::min)(hi,std::scalbn(std::abs(det)/largest,p-e))};
}

} // namespace detail

// Values only. Triangular specialisation follows the scale-first approach
// of LAPACK DLAS2. The general path uses a compensated determinant.
// Keep the existing Jacobi method when a caller needs singular vectors.
inline std::array<double,2> singular_pair(double a,double b,double c,double d) noexcept {
    const double x=std::abs(a),y=std::abs(b),z=std::abs(c),w=std::abs(d);
    // Opposite corners form a diagonal. If either entry is zero,
    // the other diagonal supplies the two singular-value factors.
    const auto triangular=[](double big,double small,double off) noexcept
        -> std::array<double,2> {
        if(off==0)return {big,small};
        if(small==0)return {std::hypot(big,off),0};
        // DLAS2-style split. The dominant component normalises to
        // exactly one, including when both magnitudes tie.
        const bool dominant=big>=off;
        const double scale=(std::max)(big,off);
        const double u=dominant?1.:big/off;
        const double v=small/scale;
        const double g=dominant?off/big:1.;
        const double t=(std::hypot(u+v,g)+std::hypot(u-v,g))*0.5;
        return {scale*t,small*(u/t)};
    };
    const double ad_hi=(std::max)(x,w),bc_hi=(std::max)(y,z);
    const double ad_lo=(std::min)(x,w),bc_lo=(std::min)(y,z);
    if(bc_lo==0)return triangular(ad_hi,ad_lo,bc_hi);
    if(ad_lo==0)return triangular(bc_hi,bc_lo,ad_hi);
    return detail::dense_pair(a,b,c,d,(std::max)(ad_hi,bc_hi));
}

// Dense row-major Matrix (rows x cols)
template <typename S>
struct Matrix {
    std::size_t rows = 0;
    std::size_t cols = 0;
    std::vector<S> data;

    Matrix() = default;
    Matrix(std::size_t r, std::size_t c, S val = ScalarTraits<S>::from(0.0))
        : rows(r), cols(c), data(r * c, val) {}

    S& operator()(std::size_t i, std::size_t j) noexcept { return data[i * cols + j]; }
    const S& operator()(std::size_t i, std::size_t j) const noexcept { return data[i * cols + j]; }
};

template <typename S>
struct SvdResult {
    Matrix<S> U;          // rows x k (orthonormal columns)
    std::vector<S> sigma; // descending singular values (length k)
    Matrix<S> V;          // cols x k (orthonormal columns)
};

// One-sided cyclic Jacobi SVD for general m x n matrix A (handles m >= n directly,
// transposes if m < n). Exact to machine precision in both double and mod01::dd!
template <typename S>
[[nodiscard]] inline SvdResult<S> jacobi_svd(
    const Matrix<S>& A_in,
    S tol = ScalarTraits<S>::from(0.0),
    std::size_t max_sweeps = 60) {
    using ST = ScalarTraits<S>;
    if (tol <= ST::from(0.0)) {
        tol = ST::is_dd ? ST::from(1e-30) : ST::from(1e-14);
    }
    const bool transposed = A_in.rows < A_in.cols;
    Matrix<S> B = transposed ? Matrix<S>(A_in.cols, A_in.rows) : A_in;
    if (transposed) {
        for (std::size_t i = 0; i < A_in.rows; ++i)
            for (std::size_t j = 0; j < A_in.cols; ++j)
                B(j, i) = A_in(i, j);
    }

    const std::size_t m = B.rows;
    const std::size_t n = B.cols;
    Matrix<S> V(n, n, ST::from(0.0));
    for (std::size_t i = 0; i < n; ++i) V(i, i) = ST::from(1.0);

    for (std::size_t sweep = 0; sweep < max_sweeps; ++sweep) {
        bool converged = true;
        for (std::size_t p = 0; p + 1 < n; ++p) {
            for (std::size_t q = p + 1; q < n; ++q) {
                S alpha = ST::from(0.0), beta = ST::from(0.0), gamma = ST::from(0.0);
                for (std::size_t i = 0; i < m; ++i) {
                    const S bp = B(i, p), bq = B(i, q);
                    alpha = alpha + bp * bp;
                    beta = beta + bq * bq;
                    gamma = gamma + bp * bq;
                }
                const S denom_chk = ST::sqrt(alpha * beta);
                if (denom_chk <= ST::from(0.0) || ST::abs(gamma) <= tol * denom_chk) continue;
                converged = false;

                const S zeta = (beta - alpha) / (ST::from(2.0) * gamma);
                const S sign_z = zeta >= ST::from(0.0) ? ST::from(1.0) : ST::from(-1.0);
                const S t = sign_z / (ST::abs(zeta) + ST::sqrt(ST::from(1.0) + zeta * zeta));
                const S c = ST::from(1.0) / ST::sqrt(ST::from(1.0) + t * t);
                const S s = c * t;

                for (std::size_t i = 0; i < m; ++i) {
                    const S bp = B(i, p), bq = B(i, q);
                    B(i, p) = c * bp - s * bq;
                    B(i, q) = s * bp + c * bq;
                }
                for (std::size_t i = 0; i < n; ++i) {
                    const S vp = V(i, p), vq = V(i, q);
                    V(i, p) = c * vp - s * vq;
                    V(i, q) = s * vp + c * vq;
                }
            }
        }
        if (converged) break;
    }

    std::vector<S> sigma(n, ST::from(0.0));
    for (std::size_t j = 0; j < n; ++j) {
        S s2 = ST::from(0.0);
        for (std::size_t i = 0; i < m; ++i) s2 = s2 + B(i, j) * B(i, j);
        sigma[j] = ST::sqrt(s2);
    }
    // Reuse the two working matrices when the two columns are in order.
    if (n==2 && sigma[0]>=sigma[1]) {
        for (std::size_t j=0;j<n;++j) {
            const S inv=sigma[j]>ST::from(0.0) ? ST::from(1.0)/sigma[j] : ST::from(0.0);
            for (std::size_t i=0;i<m;++i) B(i,j)=B(i,j)*inv;
        }
        if (transposed) return {std::move(V),std::move(sigma),std::move(B)};
        return {std::move(B),std::move(sigma),std::move(V)};
    }
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return sigma[a] > sigma[b];
    });

    Matrix<S> U(m, n, ST::from(0.0));
    Matrix<S> Vs(n, n, ST::from(0.0));
    std::vector<S> sig_sorted(n, ST::from(0.0));
    for (std::size_t k = 0; k < n; ++k) {
        const std::size_t j = order[k];
        sig_sorted[k] = sigma[j];
        const S inv = sigma[j] > ST::from(0.0) ? ST::from(1.0) / sigma[j] : ST::from(0.0);
        for (std::size_t i = 0; i < m; ++i) U(i, k) = B(i, j) * inv;
        for (std::size_t i = 0; i < n; ++i) Vs(i, k) = V(i, j);
    }

    if (transposed) {
        return {std::move(Vs), std::move(sig_sorted), std::move(U)};
    }
    return {std::move(U), std::move(sig_sorted), std::move(Vs)};
}

// Dense Order-3 Tensor X(i, j, k) with dimensions (n0, n1, n2)
template <typename S>
struct Tensor3 {
    std::size_t n0 = 0, n1 = 0, n2 = 0;
    std::vector<S> data;

    Tensor3() = default;
    Tensor3(std::size_t d0, std::size_t d1, std::size_t d2, S val = ScalarTraits<S>::from(0.0))
        : n0(d0), n1(d1), n2(d2), data(d0 * d1 * d2, val) {}

    S& operator()(std::size_t i, std::size_t j, std::size_t k) noexcept {
        return data[(i * n1 + j) * n2 + k];
    }
    const S& operator()(std::size_t i, std::size_t j, std::size_t k) const noexcept {
        return data[(i * n1 + j) * n2 + k];
    }

    [[nodiscard]] S frob_norm() const {
        using ST = ScalarTraits<S>;
        S s = ST::from(0.0);
        for (const auto& x : data) s = s + x * x;
        return ST::sqrt(s);
    }

    [[nodiscard]] Matrix<S> unfold(int mode) const {
        if (mode == 0) {
            Matrix<S> M(n0, n1 * n2);
            for (std::size_t i = 0; i < n0; ++i)
                for (std::size_t j = 0; j < n1; ++j)
                    for (std::size_t k = 0; k < n2; ++k)
                        M(i, j * n2 + k) = (*this)(i, j, k);
            return M;
        }
        if (mode == 1) {
            Matrix<S> M(n1, n0 * n2);
            for (std::size_t i = 0; i < n0; ++i)
                for (std::size_t j = 0; j < n1; ++j)
                    for (std::size_t k = 0; k < n2; ++k)
                        M(j, i * n2 + k) = (*this)(i, j, k);
            return M;
        }
        Matrix<S> M(n2, n0 * n1);
        for (std::size_t i = 0; i < n0; ++i)
            for (std::size_t j = 0; j < n1; ++j)
                for (std::size_t k = 0; k < n2; ++k)
                    M(k, i * n1 + j) = (*this)(i, j, k);
        return M;
    }
};

template <typename S>
struct TuckerResult {
    Tensor3<S> core;
    Matrix<S> U0, U1, U2;
    S truncated_bound_sq = ScalarTraits<S>::from(0.0);
};

// Truncated HOSVD / Tucker decomposition with multilinear rank (r0, r1, r2).
template <typename S>
[[nodiscard]] inline TuckerResult<S> hosvd_tucker(
    const Tensor3<S>& X,
    std::size_t r0, std::size_t r1, std::size_t r2) {
    using ST = ScalarTraits<S>;
    r0 = std::min(r0, X.n0);
    r1 = std::min(r1, X.n1);
    r2 = std::min(r2, X.n2);

    auto svd0 = jacobi_svd(X.unfold(0));
    auto svd1 = jacobi_svd(X.unfold(1));
    auto svd2 = jacobi_svd(X.unfold(2));

    auto trunc_cols = [](const Matrix<S>& U, std::size_t r) {
        Matrix<S> out(U.rows, r);
        for (std::size_t i = 0; i < U.rows; ++i)
            for (std::size_t j = 0; j < r; ++j)
                out(i, j) = U(i, j);
        return out;
    };

    TuckerResult<S> res;
    res.U0 = trunc_cols(svd0.U, r0);
    res.U1 = trunc_cols(svd1.U, r1);
    res.U2 = trunc_cols(svd2.U, r2);

    // Quasi-optimal error bound: sum of squared discarded singular values
    S b2 = ST::from(0.0);
    for (std::size_t i = r0; i < svd0.sigma.size(); ++i) b2 = b2 + svd0.sigma[i] * svd0.sigma[i];
    for (std::size_t i = r1; i < svd1.sigma.size(); ++i) b2 = b2 + svd1.sigma[i] * svd1.sigma[i];
    for (std::size_t i = r2; i < svd2.sigma.size(); ++i) b2 = b2 + svd2.sigma[i] * svd2.sigma[i];
    res.truncated_bound_sq = b2;

    // Core G = X x_0 U0^T x_1 U1^T x_2 U2^T
    Tensor3<S> t0(r0, X.n1, X.n2);
    for (std::size_t a = 0; a < r0; ++a)
        for (std::size_t j = 0; j < X.n1; ++j)
            for (std::size_t k = 0; k < X.n2; ++k) {
                S s = ST::from(0.0);
                for (std::size_t i = 0; i < X.n0; ++i) s = s + X(i, j, k) * res.U0(i, a);
                t0(a, j, k) = s;
            }
    Tensor3<S> t1(r0, r1, X.n2);
    for (std::size_t a = 0; a < r0; ++a)
        for (std::size_t b = 0; b < r1; ++b)
            for (std::size_t k = 0; k < X.n2; ++k) {
                S s = ST::from(0.0);
                for (std::size_t j = 0; j < X.n1; ++j) s = s + t0(a, j, k) * res.U1(j, b);
                t1(a, b, k) = s;
            }
    res.core = Tensor3<S>(r0, r1, r2);
    for (std::size_t a = 0; a < r0; ++a)
        for (std::size_t b = 0; b < r1; ++b)
            for (std::size_t c = 0; c < r2; ++c) {
                S s = ST::from(0.0);
                for (std::size_t k = 0; k < X.n2; ++k) s = s + t1(a, b, k) * res.U2(k, c);
                res.core(a, b, c) = s;
            }
    return res;
}

template <typename S>
[[nodiscard]] inline Tensor3<S> tucker_reconstruct(const TuckerResult<S>& t) {
    using ST = ScalarTraits<S>;
    const std::size_t n0 = t.U0.rows, n1 = t.U1.rows, n2 = t.U2.rows;
    const std::size_t r0 = t.core.n0, r1 = t.core.n1, r2 = t.core.n2;

    Tensor3<S> s0(n0, r1, r2);
    for (std::size_t i = 0; i < n0; ++i)
        for (std::size_t b = 0; b < r1; ++b)
            for (std::size_t c = 0; c < r2; ++c) {
                S s = ST::from(0.0);
                for (std::size_t a = 0; a < r0; ++a) s = s + t.core(a, b, c) * t.U0(i, a);
                s0(i, b, c) = s;
            }
    Tensor3<S> s1(n0, n1, r2);
    for (std::size_t i = 0; i < n0; ++i)
        for (std::size_t j = 0; j < n1; ++j)
            for (std::size_t c = 0; c < r2; ++c) {
                S s = ST::from(0.0);
                for (std::size_t b = 0; b < r1; ++b) s = s + s0(i, b, c) * t.U1(j, b);
                s1(i, j, c) = s;
            }
    Tensor3<S> out(n0, n1, n2);
    for (std::size_t i = 0; i < n0; ++i)
        for (std::size_t j = 0; j < n1; ++j)
            for (std::size_t k = 0; k < n2; ++k) {
                S s = ST::from(0.0);
                for (std::size_t c = 0; c < r2; ++c) s = s + s1(i, j, c) * t.U2(k, c);
                out(i, j, k) = s;
            }
    return out;
}

// Small dense SPD linear solve (Gaussian elimination with partial pivoting) for CP-ALS normal eqs.
inline void solve_dense_linear(std::vector<double>& A, std::vector<double>& b, std::size_t n) {
    for (std::size_t k = 0; k < n; ++k) {
        std::size_t piv = k;
        double best = std::abs(A[k * n + k]);
        for (std::size_t i = k + 1; i < n; ++i) {
            if (std::abs(A[i * n + k]) > best) {
                best = std::abs(A[i * n + k]);
                piv = i;
            }
        }
        if (piv != k) {
            for (std::size_t j = k; j < n; ++j) std::swap(A[k * n + j], A[piv * n + j]);
            std::swap(b[k], b[piv]);
        }
        const double diag = std::abs(A[k * n + k]) > 1e-15 ? A[k * n + k] : 1e-15;
        for (std::size_t i = k + 1; i < n; ++i) {
            const double f = A[i * n + k] / diag;
            for (std::size_t j = k; j < n; ++j) A[i * n + j] -= f * A[k * n + j];
            b[i] -= f * b[k];
        }
    }
    for (std::size_t i = n; i-- > 0;) {
        double s = b[i];
        for (std::size_t j = i + 1; j < n; ++j) s -= A[i * n + j] * b[j];
        b[i] = s / (std::abs(A[i * n + i]) > 1e-15 ? A[i * n + i] : 1e-15);
    }
}

struct CpResult {
    std::vector<double> lambda;
    Matrix<double> A, B, C;
    double rel_error = 0.0;
    std::size_t iterations = 0;
};

// CP-ALS decomposition for Order-3 Tensor X ≈ sum_r lambda_r (a_r ⊗ b_r ⊗ c_r)
[[nodiscard]] inline CpResult cp_als_3d(
    const Tensor3<double>& X,
    std::size_t rank,
    std::size_t max_iters = 200,
    double tol = 1e-11) {
    CpResult res;
    res.lambda.assign(rank, 1.0);
    res.A = Matrix<double>(X.n0, rank);
    res.B = Matrix<double>(X.n1, rank);
    res.C = Matrix<double>(X.n2, rank);

    // Deterministic sinusoidal initialization avoiding collinear columns
    for (std::size_t r = 0; r < rank; ++r) {
        const double f = static_cast<double>(r + 1);
        for (std::size_t i = 0; i < X.n0; ++i) res.A(i, r) = std::sin(f * (i + 1) * 0.73) + 0.5;
        for (std::size_t j = 0; j < X.n1; ++j) res.B(j, r) = std::cos(f * (j + 1) * 0.61) + 0.5;
        for (std::size_t k = 0; k < X.n2; ++k) res.C(k, r) = std::sin(f * (k + 1) * 0.97 + 0.4) + 0.5;
    }

    auto gram = [](const Matrix<double>& M, std::size_t R) {
        std::vector<double> G(R * R, 0.0);
        for (std::size_t p = 0; p < R; ++p)
            for (std::size_t q = 0; q < R; ++q) {
                double s = 0.0;
                for (std::size_t i = 0; i < M.rows; ++i) s += M(i, p) * M(i, q);
                G[p * R + q] = s;
            }
        return G;
    };

    auto norm_cols = [](Matrix<double>& M, std::vector<double>& lam) {
        for (std::size_t r = 0; r < M.cols; ++r) {
            double s = 0.0;
            for (std::size_t i = 0; i < M.rows; ++i) s += M(i, r) * M(i, r);
            const double nrm = std::sqrt(s);
            lam[r] = nrm;
            if (nrm > 1e-15) {
                for (std::size_t i = 0; i < M.rows; ++i) M(i, r) /= nrm;
            }
        }
    };

    const double xnorm = std::max(X.frob_norm(), 1e-15);
    auto eval_rel_err = [&]() {
        double err2 = 0.0;
        for (std::size_t i = 0; i < X.n0; ++i)
            for (std::size_t j = 0; j < X.n1; ++j)
                for (std::size_t k = 0; k < X.n2; ++k) {
                    double rec = 0.0;
                    for (std::size_t r = 0; r < rank; ++r)
                        rec += res.lambda[r] * res.A(i, r) * res.B(j, r) * res.C(k, r);
                    const double d = X(i, j, k) - rec;
                    err2 += d * d;
                }
        return std::sqrt(err2) / xnorm;
    };

    for (std::size_t it = 0; it < max_iters; ++it) {
        // Update A: (X_(0) * (B ⊙ C)) * ((B^T B) * (C^T C))^-1
        {
            auto GB = gram(res.B, rank), GC = gram(res.C, rank);
            std::vector<double> G(rank * rank);
            for (std::size_t idx = 0; idx < rank * rank; ++idx) G[idx] = GB[idx] * GC[idx];
            for (std::size_t r = 0; r < rank; ++r) G[r * rank + r] += 1e-12;
            for (std::size_t i = 0; i < X.n0; ++i) {
                std::vector<double> rhs(rank, 0.0);
                for (std::size_t j = 0; j < X.n1; ++j)
                    for (std::size_t k = 0; k < X.n2; ++k) {
                        const double xval = X(i, j, k);
                        for (std::size_t r = 0; r < rank; ++r)
                            rhs[r] += xval * res.B(j, r) * res.C(k, r);
                    }
                auto Gcopy = G;
                solve_dense_linear(Gcopy, rhs, rank);
                for (std::size_t r = 0; r < rank; ++r) res.A(i, r) = rhs[r];
            }
            norm_cols(res.A, res.lambda);
        }
        // Update B
        {
            auto GA = gram(res.A, rank), GC = gram(res.C, rank);
            std::vector<double> G(rank * rank);
            for (std::size_t idx = 0; idx < rank * rank; ++idx) G[idx] = GA[idx] * GC[idx];
            for (std::size_t r = 0; r < rank; ++r) G[r * rank + r] += 1e-12;
            for (std::size_t j = 0; j < X.n1; ++j) {
                std::vector<double> rhs(rank, 0.0);
                for (std::size_t i = 0; i < X.n0; ++i)
                    for (std::size_t k = 0; k < X.n2; ++k) {
                        const double xval = X(i, j, k);
                        for (std::size_t r = 0; r < rank; ++r)
                            rhs[r] += xval * res.A(i, r) * res.C(k, r);
                    }
                auto Gcopy = G;
                solve_dense_linear(Gcopy, rhs, rank);
                for (std::size_t r = 0; r < rank; ++r) res.B(j, r) = rhs[r];
            }
            norm_cols(res.B, res.lambda);
        }
        // Update C
        {
            auto GA = gram(res.A, rank), GB = gram(res.B, rank);
            std::vector<double> G(rank * rank);
            for (std::size_t idx = 0; idx < rank * rank; ++idx) G[idx] = GA[idx] * GB[idx];
            for (std::size_t r = 0; r < rank; ++r) G[r * rank + r] += 1e-12;
            for (std::size_t k = 0; k < X.n2; ++k) {
                std::vector<double> rhs(rank, 0.0);
                for (std::size_t i = 0; i < X.n0; ++i)
                    for (std::size_t j = 0; j < X.n1; ++j) {
                        const double xval = X(i, j, k);
                        for (std::size_t r = 0; r < rank; ++r)
                            rhs[r] += xval * res.A(i, r) * res.B(j, r);
                    }
                auto Gcopy = G;
                solve_dense_linear(Gcopy, rhs, rank);
                for (std::size_t r = 0; r < rank; ++r) res.C(k, r) = rhs[r];
            }
            norm_cols(res.C, res.lambda);
        }

        res.iterations = it + 1;
        res.rel_error = eval_rel_err();
        if (res.rel_error <= tol) break;
    }
    return res;
}

// Tensor Train (TT-SVD) for Order-3 Tensor X -> G0 (1,n0,r1), G1 (r1,n1,r2), G2 (r2,n2,1)
struct TensorTrain3 {
    Tensor3<double> G0, G1, G2;
    std::size_t r1 = 0, r2 = 0;
    double compression_ratio = 1.0;
};

[[nodiscard]] inline TensorTrain3 tt_svd_3d(const Tensor3<double>& X, double rel_tol = 1e-10) {
    const double xnorm = std::max(X.frob_norm(), 1e-15);
    const double delta = (rel_tol / std::sqrt(2.0)) * xnorm;

    auto pick_rank = [&](const std::vector<double>& sig) {
        double tail = 0.0;
        std::size_t k = sig.size();
        for (std::size_t i = sig.size(); i-- > 0;) {
            if (tail + sig[i] * sig[i] <= delta * delta && i > 0) {
                tail += sig[i] * sig[i];
                k = i;
            } else {
                break;
            }
        }
        return std::max<std::size_t>(1, k);
    };

    // Split mode 0 from (1,2)
    auto s1 = jacobi_svd(X.unfold(0));
    const std::size_t r1 = pick_rank(s1.sigma);

    TensorTrain3 tt;
    tt.r1 = r1;
    tt.G0 = Tensor3<double>(1, X.n0, r1);
    for (std::size_t i = 0; i < X.n0; ++i)
        for (std::size_t a = 0; a < r1; ++a)
            tt.G0(0, i, a) = s1.U(i, a);

    // Remainder M1 = diag(sigma) * V^T reshaped to (r1 * n1, n2)
    Matrix<double> M1(r1 * X.n1, X.n2);
    for (std::size_t a = 0; a < r1; ++a)
        for (std::size_t j = 0; j < X.n1; ++j)
            for (std::size_t k = 0; k < X.n2; ++k)
                M1(a * X.n1 + j, k) = s1.sigma[a] * s1.V(j * X.n2 + k, a);

    auto s2 = jacobi_svd(M1);
    const std::size_t r2 = pick_rank(s2.sigma);
    tt.r2 = r2;

    tt.G1 = Tensor3<double>(r1, X.n1, r2);
    for (std::size_t a = 0; a < r1; ++a)
        for (std::size_t j = 0; j < X.n1; ++j)
            for (std::size_t b = 0; b < r2; ++b)
                tt.G1(a, j, b) = s2.U(a * X.n1 + j, b);

    tt.G2 = Tensor3<double>(r2, X.n2, 1);
    for (std::size_t b = 0; b < r2; ++b)
        for (std::size_t k = 0; k < X.n2; ++k)
            tt.G2(b, k, 0) = s2.sigma[b] * s2.V(k, b);

    const double orig = static_cast<double>(X.n0 * X.n1 * X.n2);
    const double comp = static_cast<double>(tt.G0.data.size() + tt.G1.data.size() + tt.G2.data.size());
    tt.compression_ratio = orig / std::max(1.0, comp);
    return tt;
}

[[nodiscard]] inline Tensor3<double> tt_reconstruct_3d(const TensorTrain3& tt) {
    const std::size_t n0 = tt.G0.n1, n1 = tt.G1.n1, n2 = tt.G2.n1;
    Tensor3<double> out(n0, n1, n2, 0.0);
    for (std::size_t i = 0; i < n0; ++i)
        for (std::size_t j = 0; j < n1; ++j)
            for (std::size_t k = 0; k < n2; ++k) {
                double s = 0.0;
                for (std::size_t a = 0; a < tt.r1; ++a)
                    for (std::size_t b = 0; b < tt.r2; ++b)
                        s += tt.G0(0, i, a) * tt.G1(a, j, b) * tt.G2(b, k, 0);
                out(i, j, k) = s;
            }
    return out;
}

} // namespace mtb::math::mod14
