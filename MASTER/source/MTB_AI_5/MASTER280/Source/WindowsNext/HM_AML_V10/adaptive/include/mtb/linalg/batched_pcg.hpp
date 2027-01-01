#pragma once
#include "core.hpp"
#include "preconditioners.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

namespace mtb::linalg {

struct BatchedSolveStats {
    bool all_converged = false;
    int iterations = 0;
    double solve_ms = 0.0;
    std::vector<double> max_true_rel_residuals;
};

// Row-major SpMV for K simultaneous vectors: Y[i, 0..K-1] = sum_j A_ij * X[j, 0..K-1]
inline void apply_batched_operator(const LinearOperator& op,
                                   int32_t n,
                                   int32_t k,
                                   std::span<const double> X,
                                   std::span<double> Y,
                                   BackendTarget backend) {
    if (op.kind() == OperatorKind::SparseCSR) {
        const auto& mat = static_cast<const CsrOperator&>(op).matrix();
        const auto* rp = mat.row_ptr.data();
        const auto* ci = mat.col_idx.data();
        const auto* val = mat.values.data();

        #pragma omp parallel for schedule(static)
        for (int32_t i = 0; i < n; ++i) {
            double* y_row = Y.data() + static_cast<size_t>(i) * k;
            for (int32_t c = 0; c < k; ++c) y_row[c] = 0.0;

            for (int32_t idx = rp[i]; idx < rp[i + 1]; ++idx) {
                const double a_ij = val[idx];
                const double* x_row = X.data() + static_cast<size_t>(ci[idx]) * k;
                #pragma omp simd
                for (int32_t c = 0; c < k; ++c) {
                    y_row[c] += a_ij * x_row[c];
                }
            }
        }
        return;
    }

    // Fallback per-column for Matrix-Free stencil
    std::vector<double> col_in(n), col_out(n);
    for (int32_t c = 0; c < k; ++c) {
        for (int32_t i = 0; i < n; ++i) col_in[i] = X[static_cast<size_t>(i) * k + c];
        op.apply(col_in, col_out, backend);
        for (int32_t i = 0; i < n; ++i) Y[static_cast<size_t>(i) * k + c] = col_out[i];
    }
}

inline BatchedSolveStats solve_batched_pcg(const LinearOperator& op,
                                           int32_t n,
                                           int32_t k,
                                           std::span<const double> B,
                                           std::span<double> X,
                                           double rel_tol = 1e-7,
                                           int max_iters = 500) {
    auto t0 = std::chrono::steady_clock::now();
    const size_t total = static_cast<size_t>(n) * k;

    JacobiPreconditioner jacobi;
    jacobi.setup(op, BackendTarget::CpuOpenMP);
    std::vector<double> inv_diag(n);
    op.extract_diagonal(inv_diag);
    for (int32_t i = 0; i < n; ++i) {
        inv_diag[i] = std::abs(inv_diag[i]) > 1e-30 ? (1.0 / inv_diag[i]) : 1.0;
    }

    std::vector<double> R(total, 0.0);
    std::vector<double> Z(total, 0.0);
    std::vector<double> P(total, 0.0);
    std::vector<double> AP(total, 0.0);

    apply_batched_operator(op, n, k, X, AP, BackendTarget::CpuOpenMP);

    std::vector<double> b_norm(k, 0.0), rz_old(k, 0.0);
    #pragma omp parallel for schedule(static)
    for (int32_t i = 0; i < n; ++i) {
        const size_t base = static_cast<size_t>(i) * k;
        const double d_inv = inv_diag[i];
        for (int32_t c = 0; c < k; ++c) {
            R[base + c] = B[base + c] - AP[base + c];
            Z[base + c] = d_inv * R[base + c];
            P[base + c] = Z[base + c];
        }
    }

    for (int32_t i = 0; i < n; ++i) {
        const size_t base = static_cast<size_t>(i) * k;
        for (int32_t c = 0; c < k; ++c) {
            b_norm[c] += B[base + c] * B[base + c];
            rz_old[c] += R[base + c] * Z[base + c];
        }
    }
    for (int32_t c = 0; c < k; ++c) b_norm[c] = std::max(1e-30, std::sqrt(b_norm[c]));

    std::vector<bool> done(k, false);
    int iter = 0;

    for (; iter < max_iters; ++iter) {
        apply_batched_operator(op, n, k, P, AP, BackendTarget::CpuOpenMP);

        std::vector<double> pAp(k, 0.0);
        for (int32_t i = 0; i < n; ++i) {
            const size_t base = static_cast<size_t>(i) * k;
            for (int32_t c = 0; c < k; ++c) {
                pAp[c] += P[base + c] * AP[base + c];
            }
        }

        std::vector<double> alpha(k, 0.0);
        for (int32_t c = 0; c < k; ++c) {
            if (!done[c] && std::abs(pAp[c]) > 1e-30) alpha[c] = rz_old[c] / pAp[c];
        }

        #pragma omp parallel for schedule(static)
        for (int32_t i = 0; i < n; ++i) {
            const size_t base = static_cast<size_t>(i) * k;
            const double d_inv = inv_diag[i];
            for (int32_t c = 0; c < k; ++c) {
                if (done[c]) continue;
                X[base + c] += alpha[c] * P[base + c];
                R[base + c] -= alpha[c] * AP[base + c];
                Z[base + c] = d_inv * R[base + c];
            }
        }

        std::vector<double> r_norm_sq(k, 0.0), rz_new(k, 0.0);
        for (int32_t i = 0; i < n; ++i) {
            const size_t base = static_cast<size_t>(i) * k;
            for (int32_t c = 0; c < k; ++c) {
                r_norm_sq[c] += R[base + c] * R[base + c];
                rz_new[c] += R[base + c] * Z[base + c];
            }
        }

        bool all_ok = true;
        std::vector<double> beta(k, 0.0);
        for (int32_t c = 0; c < k; ++c) {
            if (std::sqrt(r_norm_sq[c]) / b_norm[c] <= rel_tol) {
                done[c] = true;
            } else {
                all_ok = false;
                if (std::abs(rz_old[c]) > 1e-30) beta[c] = rz_new[c] / rz_old[c];
            }
        }
        if (all_ok) {
            ++iter;
            break;
        }

        #pragma omp parallel for schedule(static)
        for (int32_t i = 0; i < n; ++i) {
            const size_t base = static_cast<size_t>(i) * k;
            for (int32_t c = 0; c < k; ++c) {
                if (!done[c]) P[base + c] = Z[base + c] + beta[c] * P[base + c];
            }
        }
        rz_old = rz_new;
    }

    // Explicit True Residual Verification across all K channels
    apply_batched_operator(op, n, k, X, AP, BackendTarget::CpuOpenMP);
    std::vector<double> true_rel(k, 0.0);
    for (int32_t i = 0; i < n; ++i) {
        const size_t base = static_cast<size_t>(i) * k;
        for (int32_t c = 0; c < k; ++c) {
            double diff = B[base + c] - AP[base + c];
            true_rel[c] += diff * diff;
        }
    }
    bool verified = true;
    for (int32_t c = 0; c < k; ++c) {
        true_rel[c] = std::sqrt(true_rel[c]) / b_norm[c];
        if (!std::isfinite(true_rel[c]) || true_rel[c] > rel_tol) verified = false;
    }

    auto t1 = std::chrono::steady_clock::now();
    return BatchedSolveStats{
        verified,
        iter,
        std::chrono::duration<double, std::milli>(t1 - t0).count(),
        std::move(true_rel)
    };
}

} // namespace mtb::linalg
