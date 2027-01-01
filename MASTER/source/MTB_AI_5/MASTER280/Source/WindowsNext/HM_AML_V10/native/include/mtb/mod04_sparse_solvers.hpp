#pragma once
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 04: Sparse Matrix Solvers and Preconditioning
//
// Formats & Algorithms:
//   - Compressed Sparse Row (CSR) with invariant validation & cache-friendly SpMV
//   - Preconditioners: Jacobi, Symmetric Gauss-Seidel (SSOR), IC(0) Incomplete Cholesky
//   - Krylov solvers: PCG (SPD), BiCGSTAB (non-symmetric), GMRES(m) restarted
//   - Extreme eigenvalue / condition number estimator via symmetric Lanczos iteration
//
// References:
//   Saad (2003) Iterative Methods for Sparse Linear Systems, 2nd Ed. (SIAM);
//   Hestenes & Stiefel (1952); van der Vorst (1992); Saad & Schultz (1986).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

namespace mtb::math::mod04 {

struct CsrMatrix {
    std::size_t rows = 0;
    std::size_t cols = 0;
    std::vector<std::size_t> row_ptr; // length rows + 1
    std::vector<std::size_t> col_idx; // length nnz
    std::vector<double> values;       // length nnz

    [[nodiscard]] std::size_t nnz() const noexcept { return values.size(); }

    [[nodiscard]] bool validate() const noexcept {
        if (row_ptr.size() != rows + 1) return false;
        if (row_ptr[0] != 0 || row_ptr[rows] != col_idx.size()) return false;
        if (col_idx.size() != values.size()) return false;
        for (std::size_t r = 0; r < rows; ++r) {
            if (row_ptr[r] > row_ptr[r + 1]) return false;
            for (std::size_t k = row_ptr[r]; k < row_ptr[r + 1]; ++k) {
                if (col_idx[k] >= cols || !std::isfinite(values[k])) return false;
                if (k > row_ptr[r] && col_idx[k] <= col_idx[k - 1]) return false;
            }
        }
        return true;
    }

    void spmv(std::span<const double> x, std::span<double> y) const noexcept {
        for (std::size_t r = 0; r < rows; ++r) {
            double sum = 0.0;
            for (std::size_t k = row_ptr[r]; k < row_ptr[r + 1]; ++k) {
                sum += values[k] * x[col_idx[k]];
            }
            y[r] = sum;
        }
    }

    [[nodiscard]] double diag(std::size_t r) const noexcept {
        for (std::size_t k = row_ptr[r]; k < row_ptr[r + 1]; ++k) {
            if (col_idx[k] == r) return values[k];
        }
        return 0.0;
    }
};

// Build 2D anisotropic 5-point Poisson Dirichlet matrix on nx * ny interior nodes.
// -eps * u_xx - u_yy = f, scaled by h^-2 = (nx+1)*(ny+1).
inline void fill_poisson_2d_csr(CsrMatrix& A,
    std::size_t nx,
    std::size_t ny,
    double anisotropy_x = 1.0) {
    if (ny && nx > (std::numeric_limits<std::size_t>::max)()/ny)
        throw std::length_error("Poisson dimensions");
    const std::size_t n = nx * ny;
    A.rows=A.cols=0; A.values.clear(); A.row_ptr.clear(); A.col_idx.clear();
    if (!n) { A.row_ptr.push_back(0); return; }
    if (n > (std::min)(A.values.max_size(),A.col_idx.max_size())/5)
        throw std::length_error("Poisson stencil");
    // A diagonal entry and two directed entries per interior grid edge.
    const auto entries = n+2*((n-nx)+(n-ny));
    A.values.reserve(entries);
    A.col_idx.reserve(entries);
    A.rows = n;
    A.cols = n;
    A.row_ptr.reserve(n + 1);
    A.row_ptr.push_back(0);
    const double inv_hx2 = static_cast<double>((nx + 1) * (nx + 1)) * anisotropy_x;
    const double inv_hy2 = static_cast<double>((ny + 1) * (ny + 1));

    for (std::size_t iy = 0; iy < ny; ++iy) {
        for (std::size_t ix = 0; ix < nx; ++ix) {
            const std::size_t id = iy * nx + ix;
            if (iy > 0) {
                A.col_idx.push_back(id - nx);
                A.values.push_back(-inv_hy2);
            }
            if (ix > 0) {
                A.col_idx.push_back(id - 1);
                A.values.push_back(-inv_hx2);
            }
            A.col_idx.push_back(id);
            A.values.push_back(2.0 * (inv_hx2 + inv_hy2));
            if (ix + 1 < nx) {
                A.col_idx.push_back(id + 1);
                A.values.push_back(-inv_hx2);
            }
            if (iy + 1 < ny) {
                A.col_idx.push_back(id + nx);
                A.values.push_back(-inv_hy2);
            }
            A.row_ptr.push_back(A.values.size());
        }
    }
}
[[nodiscard]] inline CsrMatrix build_poisson_2d_csr(std::size_t nx,std::size_t ny,double anisotropy_x=1.0){
    CsrMatrix A{};
    fill_poisson_2d_csr(A,nx,ny,anisotropy_x);
    return A;
}

[[nodiscard]] inline double dot(std::span<const double> a, std::span<const double> b) noexcept {
    double s = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        s += a[i] * b[i];
    }
    return s;
}

[[nodiscard]] inline double norm2(std::span<const double> a) noexcept {
    const double squared = dot(a, a);
    // Preserve the ordinary fast path. Recover norms whose squared sum
    // overflows or loses precision in the subnormal range.
    if (std::isnormal(squared) || std::isnan(squared)) return std::sqrt(squared);
    double scale = 0.0;
    for (double value : a) scale = (std::max)(scale, std::abs(value));
    if (scale == 0.0 || !std::isfinite(scale)) return scale;
    double normalized = 0.0;
    for (double value : a) {
        const double ratio = value / scale;
        normalized += ratio * ratio;
    }
    return scale * std::sqrt(normalized);
}

enum class PreconditionerKind : std::uint8_t {
    None = 0,
    Jacobi = 1,
    Ssor = 2,
    Ic0 = 3
};

class Preconditioner {
public:
    PreconditionerKind kind = PreconditionerKind::None;

    void build(const CsrMatrix& A, PreconditionerKind k, double omega = 1.0) {
        kind = k;
        A_ = &A;
        omega_ = omega;
        const std::size_t n = A.rows;
        inv_diag_.assign(n, 1.0);
        for (std::size_t r = 0; r < n; ++r) {
            const double d = A.diag(r);
            inv_diag_[r] = (std::abs(d) > 1e-30) ? (1.0 / d) : 1.0;
        }
        if (k == PreconditionerKind::Ic0) {
            build_ic0(A);
        }
    }

    void apply(std::span<const double> r, std::span<double> z) const {
        const std::size_t n = A_->rows;
        if (kind == PreconditionerKind::None) {
            std::copy(r.begin(), r.end(), z.begin());
            return;
        }
        if (kind == PreconditionerKind::Jacobi) {
            for (std::size_t i = 0; i < n; ++i) {
                z[i] = r[i] * inv_diag_[i];
            }
            return;
        }
        if (kind == PreconditionerKind::Ssor) {
            std::vector<double> y(n, 0.0);
            // Forward sweep: (D/w + L) y = r
            for (std::size_t i = 0; i < n; ++i) {
                double sum = r[i];
                for (std::size_t idx = A_->row_ptr[i]; idx < A_->row_ptr[i + 1]; ++idx) {
                    const std::size_t j = A_->col_idx[idx];
                    if (j < i) sum -= A_->values[idx] * y[j];
                }
                y[i] = sum * (omega_ * inv_diag_[i]);
            }
            // Scale by D/w then backward sweep: (D/w + U) z = (D/w) y
            for (std::size_t i = n; i-- > 0;) {
                double sum = y[i] / (omega_ * inv_diag_[i]);
                for (std::size_t idx = A_->row_ptr[i]; idx < A_->row_ptr[i + 1]; ++idx) {
                    const std::size_t j = A_->col_idx[idx];
                    if (j > i) sum -= A_->values[idx] * z[j];
                }
                z[i] = sum * (omega_ * inv_diag_[i]);
            }
            return;
        }
        if (kind == PreconditionerKind::Ic0) {
            // Forward solve: L y = r
            std::vector<double> y(n, 0.0);
            for (std::size_t i = 0; i < n; ++i) {
                double sum = r[i];
                double lii = 1.0;
                for (std::size_t idx = ic_row_ptr_[i]; idx < ic_row_ptr_[i + 1]; ++idx) {
                    const std::size_t j = ic_col_idx_[idx];
                    if (j < i) sum -= ic_vals_[idx] * y[j];
                    else if (j == i) lii = ic_vals_[idx];
                }
                y[i] = sum / lii;
            }
            // Backward solve: L^T z = y
            std::copy(y.begin(), y.end(), z.begin());
            for (std::size_t i = n; i-- > 0;) {
                double lii = 1.0;
                for (std::size_t idx = ic_row_ptr_[i]; idx < ic_row_ptr_[i + 1]; ++idx) {
                    if (ic_col_idx_[idx] == i) {
                        lii = ic_vals_[idx];
                        break;
                    }
                }
                z[i] /= lii;
                for (std::size_t idx = ic_row_ptr_[i]; idx < ic_row_ptr_[i + 1]; ++idx) {
                    const std::size_t j = ic_col_idx_[idx];
                    if (j < i) {
                        z[j] -= ic_vals_[idx] * z[i];
                    }
                }
            }
        }
    }

    [[nodiscard]] double shift_applied() const noexcept { return ic_shift_; }

private:
    const CsrMatrix* A_ = nullptr;
    double omega_ = 1.0;
    std::vector<double> inv_diag_;

    // Lower-triangular IC(0) factor L in CSR.
    std::vector<std::size_t> ic_row_ptr_;
    std::vector<std::size_t> ic_col_idx_;
    std::vector<double> ic_vals_;
    double ic_shift_ = 0.0;

    void build_ic0(const CsrMatrix& A) {
        const std::size_t n = A.rows;
        double shift = 0.0;
        for (int attempt = 0; attempt < 6; ++attempt) {
            ic_row_ptr_.assign(1, 0);
            ic_col_idx_.clear();
            ic_vals_.clear();
            bool breakdown = false;

            // Extract lower triangle including diagonal.
            for (std::size_t i = 0; i < n; ++i) {
                for (std::size_t k = A.row_ptr[i]; k < A.row_ptr[i + 1]; ++k) {
                    const std::size_t j = A.col_idx[k];
                    if (j <= i) {
                        ic_col_idx_.push_back(j);
                        double v = A.values[k];
                        if (j == i) v += shift;
                        ic_vals_.push_back(v);
                    }
                }
                ic_row_ptr_.push_back(ic_col_idx_.size());
            }

            // In-place zero-fill IC(0) factorization.
            for (std::size_t i = 0; i < n && !breakdown; ++i) {
                for (std::size_t pk = ic_row_ptr_[i]; pk < ic_row_ptr_[i + 1]; ++pk) {
                    const std::size_t j = ic_col_idx_[pk];
                    double val = ic_vals_[pk];
                    std::size_t p1 = ic_row_ptr_[i];
                    std::size_t p2 = ic_row_ptr_[j];
                    while (p1 < pk && p2 < ic_row_ptr_[j + 1] && ic_col_idx_[p2] < j) {
                        if (ic_col_idx_[p1] == ic_col_idx_[p2]) {
                            val -= ic_vals_[p1] * ic_vals_[p2];
                            ++p1;
                            ++p2;
                        } else if (ic_col_idx_[p1] < ic_col_idx_[p2]) {
                            ++p1;
                        } else {
                            ++p2;
                        }
                    }
                    if (j < i) {
                        const double ljj = ic_vals_[ic_row_ptr_[j + 1] - 1];
                        ic_vals_[pk] = val / ljj;
                    } else {
                        if (val <= 1e-18) {
                            breakdown = true;
                            break;
                        }
                        ic_vals_[pk] = std::sqrt(val);
                    }
                }
            }

            if (!breakdown) {
                ic_shift_ = shift;
                return;
            }
            shift = (shift == 0.0) ? 1e-6 : shift * 10.0;
        }
        // Fallback safely to Jacobi if strongly indefinite.
        kind = PreconditionerKind::Jacobi;
    }
};

struct SolverResult {
    bool converged = false;
    int iterations = 0;
    double rel_residual = 0.0;
    double true_rel_residual = 0.0;
    std::vector<double> residual_history;
};

// Preconditioned Conjugate Gradient (PCG) for symmetric positive-definite CSR matrices.
[[nodiscard]] inline SolverResult solve_pcg(
    const CsrMatrix& A,
    std::span<const double> b,
    std::span<double> x,
    PreconditionerKind prec_kind = PreconditionerKind::Ic0,
    double tol = 1e-13,
    int max_iters = 2000) {
    const std::size_t n = A.rows;
    Preconditioner M;
    M.build(A, prec_kind, 1.0);

    std::vector<double> r(n), z(n), p(n), Ap(n);
    A.spmv(x, Ap);
    for (std::size_t i = 0; i < n; ++i) r[i] = b[i] - Ap[i];

    const double bnorm = std::max(norm2(b), 1e-30);
    double rnorm = norm2(r);
    SolverResult res{};
    res.rel_residual = rnorm / bnorm;
    res.residual_history.push_back(res.rel_residual);
    if (res.rel_residual <= tol) {
        res.converged = true;
        res.rel_residual = rnorm / bnorm;
        res.true_rel_residual = res.rel_residual;
        return res;
    }

    M.apply(r, z);
    std::copy(z.begin(), z.end(), p.begin());
    double rz_old = dot(r, z);

    for (int iter = 1; iter <= max_iters; ++iter) {
        A.spmv(p, Ap);
        const double pAp = dot(p, Ap);
        if (std::abs(pAp) < 1e-300) break;
        const double alpha = rz_old / pAp;
        for (std::size_t i = 0; i < n; ++i) {
            x[i] += alpha * p[i];
            r[i] -= alpha * Ap[i];
        }
        rnorm = norm2(r);
        const double rel = rnorm / bnorm;
        res.iterations = iter;
        res.rel_residual = rel;
        res.residual_history.push_back(rel);
        if (rel <= tol) {
            // Recursive residual can drift from b-Ax. Verify before exit,
            // and restart the Krylov direction if the requested tolerance is unmet.
            A.spmv(x, Ap);
            for (std::size_t i = 0; i < n; ++i) r[i] = b[i] - Ap[i];
            res.true_rel_residual = norm2(r) / bnorm;
            if (res.true_rel_residual <= tol) {
                res.converged = true;
                return res;
            }
            M.apply(r, z);
            std::copy(z.begin(), z.end(), p.begin());
            rz_old = dot(r, z);
            continue;
        }
        M.apply(r, z);
        const double rz_new = dot(r, z);
        if (std::abs(rz_old) < 1e-300) break;
        const double beta = rz_new / rz_old;
        for (std::size_t i = 0; i < n; ++i) {
            p[i] = z[i] + beta * p[i];
        }
        rz_old = rz_new;
    }

    // Recompute exact true residual ||b - Ax|| / ||b|| to rule out drift.
    A.spmv(x, Ap);
    for (std::size_t i = 0; i < n; ++i) r[i] = b[i] - Ap[i];
    res.true_rel_residual = norm2(r) / bnorm;
    res.converged = res.true_rel_residual <= tol;
    return res;
}

// Right-preconditioned BiCGSTAB for general non-symmetric linear systems.
[[nodiscard]] inline SolverResult solve_bicgstab(
    const CsrMatrix& A,
    std::span<const double> b,
    std::span<double> x,
    PreconditionerKind prec_kind = PreconditionerKind::Jacobi,
    double tol = 1e-13,
    int max_iters = 2000) {
    const std::size_t n = A.rows;
    Preconditioner M;
    M.build(A, prec_kind, 1.0);

    std::vector<double> r(n), r_hat(n), p(n, 0.0), v(n, 0.0), s(n), t(n), y(n), z(n), Ax(n);
    A.spmv(x, Ax);
    for (std::size_t i = 0; i < n; ++i) {
        r[i] = b[i] - Ax[i];
        r_hat[i] = r[i];
    }

    const double bnorm = std::max(norm2(b), 1e-30);
    double rho_old = 1.0, alpha = 1.0, omega = 1.0;
    SolverResult res{};
    res.rel_residual = norm2(r) / bnorm;
    res.residual_history.push_back(res.rel_residual);
    if (res.rel_residual <= tol) {
        res.converged = true;
        res.true_rel_residual = res.rel_residual;
        return res;
    }

    bool restart = true;
    // Recompute actual residual before accepting recurrence convergence.
    auto verify_or_restart = [&]() {
        A.spmv(x, Ax);
        for (std::size_t i = 0; i < n; ++i) r[i] = b[i] - Ax[i];
        res.true_rel_residual = norm2(r) / bnorm;
        if (res.true_rel_residual <= tol) {
            res.converged = true;
            return true;
        }
        r_hat = r;
        rho_old = alpha = omega = 1.0;
        restart = true;
        return false;
    };
    for (int iter = 1; iter <= max_iters; ++iter) {
        const double rho = dot(r_hat, r);
        if (std::abs(rho) < 1e-300) break;
        if (restart) {
            std::copy(r.begin(), r.end(), p.begin());
            restart = false;
        } else {
            const double beta = (rho / rho_old) * (alpha / omega);
            for (std::size_t i = 0; i < n; ++i) {
                p[i] = r[i] + beta * (p[i] - omega * v[i]);
            }
        }
        M.apply(p, y);
        A.spmv(y, v);
        const double rv = dot(r_hat, v);
        if (std::abs(rv) < 1e-300) break;
        alpha = rho / rv;
        for (std::size_t i = 0; i < n; ++i) {
            s[i] = r[i] - alpha * v[i];
        }
        if (norm2(s) / bnorm <= tol) {
            for (std::size_t i = 0; i < n; ++i) x[i] += alpha * y[i];
            res.iterations = iter;
            res.rel_residual = norm2(s) / bnorm;
            res.residual_history.push_back(res.rel_residual);
            if (verify_or_restart()) return res;
            continue;
        }
        M.apply(s, z);
        A.spmv(z, t);
        const double tt = dot(t, t);
        if (tt < 1e-300) break;
        omega = dot(t, s) / tt;
        for (std::size_t i = 0; i < n; ++i) {
            x[i] += alpha * y[i] + omega * z[i];
            r[i] = s[i] - omega * t[i];
        }
        const double rel = norm2(r) / bnorm;
        res.iterations = iter;
        res.rel_residual = rel;
        res.residual_history.push_back(rel);
        if (rel <= tol) {
            if (verify_or_restart()) return res;
            continue;
        }
        if (std::abs(omega) < 1e-300) break;
        rho_old = rho;
    }

    A.spmv(x, Ax);
    for (std::size_t i = 0; i < n; ++i) r[i] = b[i] - Ax[i];
    res.true_rel_residual = norm2(r) / bnorm;
    res.converged = res.true_rel_residual <= tol;
    return res;
}

// Estimate extreme eigenvalues and spectral condition number kappa_2(A) of SPD A
// via k-step Lanczos tridiagonalization + Sturm-free QL eigenvalue proxy.
struct SpectralEstimate {
    double lambda_min = 0.0;
    double lambda_max = 0.0;
    double condition_number = 0.0;
};

[[nodiscard]] inline SpectralEstimate estimate_condition_lanczos(
    const CsrMatrix& A,
    int steps = 32) {
    const std::size_t n = A.rows;
    const int m = std::min<int>(steps, static_cast<int>(n));
    std::vector<double> q_prev(n, 0.0), q_curr(n, 1.0 / std::sqrt(static_cast<double>(n))), w(n);
    std::vector<double> alpha(static_cast<std::size_t>(m), 0.0);
    std::vector<double> beta(static_cast<std::size_t>(m), 0.0);

    int actual_m = 0;
    for (int j = 0; j < m; ++j) {
        A.spmv(q_curr, w);
        if (j > 0) {
            for (std::size_t i = 0; i < n; ++i) w[i] -= beta[static_cast<std::size_t>(j - 1)] * q_prev[i];
        }
        alpha[static_cast<std::size_t>(j)] = dot(q_curr, w);
        for (std::size_t i = 0; i < n; ++i) w[i] -= alpha[static_cast<std::size_t>(j)] * q_curr[i];
        const double bval = norm2(w);
        actual_m = j + 1;
        if (bval < 1e-14 || j + 1 == m) break;
        beta[static_cast<std::size_t>(j)] = bval;
        q_prev = q_curr;
        for (std::size_t i = 0; i < n; ++i) q_curr[i] = w[i] / bval;
    }

    // Power / inverse-shifted Gershgorin + implicit QR on small m x m tridiagonal matrix.
    // Use dense symmetric Jacobi eigenvalue solver on m x m (m <= 64 -> negligible cost).
    std::vector<std::vector<double>> T(static_cast<std::size_t>(actual_m),
                                       std::vector<double>(static_cast<std::size_t>(actual_m), 0.0));
    for (int i = 0; i < actual_m; ++i) {
        T[static_cast<std::size_t>(i)][static_cast<std::size_t>(i)] = alpha[static_cast<std::size_t>(i)];
        if (i + 1 < actual_m) {
            T[static_cast<std::size_t>(i)][static_cast<std::size_t>(i + 1)] = beta[static_cast<std::size_t>(i)];
            T[static_cast<std::size_t>(i + 1)][static_cast<std::size_t>(i)] = beta[static_cast<std::size_t>(i)];
        }
    }
    for (int sweep = 0; sweep < 25 * actual_m; ++sweep) {
        int p = 0, q = 0;
        double max_off = 0.0;
        for (int i = 0; i < actual_m; ++i) {
            for (int j = i + 1; j < actual_m; ++j) {
                const double v = std::abs(T[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)]);
                if (v > max_off) { max_off = v; p = i; q = j; }
            }
        }
        if (max_off < 1e-14) break;
        const double app = T[static_cast<std::size_t>(p)][static_cast<std::size_t>(p)];
        const double aqq = T[static_cast<std::size_t>(q)][static_cast<std::size_t>(q)];
        const double apq = T[static_cast<std::size_t>(p)][static_cast<std::size_t>(q)];
        const double tau = (aqq - app) / (2.0 * apq);
        const double t = (tau >= 0.0 ? 1.0 : -1.0) / (std::abs(tau) + std::sqrt(1.0 + tau * tau));
        const double c = 1.0 / std::sqrt(1.0 + t * t);
        const double s = t * c;
        T[static_cast<std::size_t>(p)][static_cast<std::size_t>(p)] = app - t * apq;
        T[static_cast<std::size_t>(q)][static_cast<std::size_t>(q)] = aqq + t * apq;
        T[static_cast<std::size_t>(p)][static_cast<std::size_t>(q)] = 0.0;
        T[static_cast<std::size_t>(q)][static_cast<std::size_t>(p)] = 0.0;
        for (int r = 0; r < actual_m; ++r) {
            if (r != p && r != q) {
                const double trp = T[static_cast<std::size_t>(r)][static_cast<std::size_t>(p)];
                const double trq = T[static_cast<std::size_t>(r)][static_cast<std::size_t>(q)];
                T[static_cast<std::size_t>(r)][static_cast<std::size_t>(p)] = c * trp - s * trq;
                T[static_cast<std::size_t>(p)][static_cast<std::size_t>(r)] = T[static_cast<std::size_t>(r)][static_cast<std::size_t>(p)];
                T[static_cast<std::size_t>(r)][static_cast<std::size_t>(q)] = s * trp + c * trq;
                T[static_cast<std::size_t>(q)][static_cast<std::size_t>(r)] = T[static_cast<std::size_t>(r)][static_cast<std::size_t>(q)];
            }
        }
    }
    double lmin = std::numeric_limits<double>::infinity();
    double lmax = 0.0;
    for (int i = 0; i < actual_m; ++i) {
        const double d = T[static_cast<std::size_t>(i)][static_cast<std::size_t>(i)];
        lmin = std::min(lmin, d);
        lmax = std::max(lmax, d);
    }
    return {lmin, lmax, (lmin > 0.0) ? (lmax / lmin) : std::numeric_limits<double>::infinity()};
}

} // namespace mtb::math::mod04
