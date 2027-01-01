#include "mtb/linalg/preconditioners.hpp"
#include <algorithm>
#include <cmath>

namespace mtb::linalg {

// --- 1. Jacobi Preconditioner ---
void JacobiPreconditioner::setup(const LinearOperator& op, BackendTarget) {
    inv_diag_.resize(op.rows());
    op.extract_diagonal(inv_diag_);
    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < inv_diag_.size(); ++i) {
        inv_diag_[i] = std::abs(inv_diag_[i]) > 1e-30 ? (1.0 / inv_diag_[i]) : 1.0;
    }
}

void JacobiPreconditioner::apply(std::span<const double> r, std::span<double> z, BackendTarget) const {
    const size_t n = r.size();
    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < n; ++i) {
        z[i] = inv_diag_[i] * r[i];
    }
}

// --- 2. Level-Scheduled Parallel IC(0) ---
void ParallelIC0Preconditioner::setup(const LinearOperator& op, BackendTarget) {
    std::shared_ptr<const CsrMatrix<double>> owned_csr;
    const CsrMatrix<double>* A = nullptr;
    if (op.kind() == OperatorKind::SparseCSR) {
        A = &static_cast<const CsrOperator&>(op).matrix();
    } else {
        owned_csr = static_cast<const MatrixFreeLaplacian3D&>(op).materialize_csr();
        A = owned_csr.get();
    }

    n_ = A->rows;
    l_row_ptr_.assign(n_ + 1, 0);
    l_col_idx_.clear();
    l_val_.clear();
    diag_inv_.assign(n_, 1.0f);
    scratch_.assign(n_, 0.0f);

    // Extract strict lower triangle structure
    for (int32_t i = 0; i < n_; ++i) {
        for (int32_t idx = A->row_ptr[i]; idx < A->row_ptr[i + 1]; ++idx) {
            int32_t j = A->col_idx[idx];
            if (j < i) {
                l_col_idx_.push_back(j);
                l_val_.push_back(static_cast<float>(A->values[idx]));
            }
        }
        l_row_ptr_[i + 1] = static_cast<int32_t>(l_col_idx_.size());
    }

    // Incomplete Cholesky IC(0) with automatic diagonal shift fallback
    double shift = 0.0;
    bool factored = false;
    for (int attempt = 0; attempt < 8 && !factored; ++attempt) {
        factored = true;
        // Reset lower values
        int32_t cursor = 0;
        for (int32_t i = 0; i < n_; ++i) {
            double diag = 0.0;
            for (int32_t idx = A->row_ptr[i]; idx < A->row_ptr[i + 1]; ++idx) {
                int32_t j = A->col_idx[idx];
                if (j < i) l_val_[cursor++] = static_cast<float>(A->values[idx]);
                else if (j == i) diag = A->values[idx] + shift;
            }
            diag_inv_[i] = static_cast<float>(diag);
        }

        std::vector<int32_t> workspace(n_, -1);
        for (int32_t i = 0; i < n_; ++i) {
            for (int32_t p = l_row_ptr_[i]; p < l_row_ptr_[i + 1]; ++p) {
                workspace[l_col_idx_[p]] = p;
            }
            double d = diag_inv_[i];
            for (int32_t p = l_row_ptr_[i]; p < l_row_ptr_[i + 1]; ++p) {
                int32_t k = l_col_idx_[p];
                double lik = l_val_[p];
                for (int32_t q = l_row_ptr_[k]; q < l_row_ptr_[k + 1]; ++q) {
                    int32_t j = l_col_idx_[q];
                    if (workspace[j] != -1) {
                        lik -= static_cast<double>(l_val_[workspace[j]]) * l_val_[q];
                    }
                }
                lik *= diag_inv_[k];
                l_val_[p] = static_cast<float>(lik);
                d -= lik * lik;
            }
            for (int32_t p = l_row_ptr_[i]; p < l_row_ptr_[i + 1]; ++p) {
                workspace[l_col_idx_[p]] = -1;
            }
            if (!(d > 1e-14) || !std::isfinite(d)) {
                factored = false;
                shift = (shift == 0.0) ? initial_shift_ : shift * 10.0;
                break;
            }
            diag_inv_[i] = static_cast<float>(1.0 / std::sqrt(d));
        }
    }
    if(!factored) throw std::runtime_error("IC(0) failed after eight shifts");
    build_level_schedule();
}

void ParallelIC0Preconditioner::build_level_schedule() {
    std::vector<int32_t> level(n_, 0);
    int32_t max_lvl = 0;
    for (int32_t i = 0; i < n_; ++i) {
        int32_t lvl = 0;
        for (int32_t p = l_row_ptr_[i]; p < l_row_ptr_[i + 1]; ++p) {
            lvl = std::max(lvl, level[l_col_idx_[p]] + 1);
        }
        level[i] = lvl;
        max_lvl = std::max(max_lvl, lvl);
    }

    std::vector<int32_t> counts(max_lvl + 1, 0);
    for (int32_t lvl : level) counts[lvl]++;

    level_ptr_.resize(max_lvl + 2, 0);
    for (int32_t l = 0; l <= max_lvl; ++l) level_ptr_[l + 1] = level_ptr_[l] + counts[l];

    level_rows_.resize(n_);
    std::vector<int32_t> offsets = level_ptr_;
    for (int32_t i = 0; i < n_; ++i) {
        level_rows_[offsets[level[i]]++] = i;
    }
}

void ParallelIC0Preconditioner::apply(std::span<const double> r, std::span<double> z, BackendTarget) const {
    const int32_t num_levels = static_cast<int32_t>(level_ptr_.size()) - 1;
    // Forward triangular solve: L * y = r (parallel across wavefront levels)
    for (int32_t lvl = 0; lvl < num_levels; ++lvl) {
        const int32_t start = level_ptr_[lvl];
        const int32_t end = level_ptr_[lvl + 1];
        #pragma omp parallel for schedule(static) if(end - start > 64)
        for (int32_t idx = start; idx < end; ++idx) {
            int32_t i = level_rows_[idx];
            float sum = static_cast<float>(r[i]);
            for (int32_t p = l_row_ptr_[i]; p < l_row_ptr_[i + 1]; ++p) {
                sum -= l_val_[p] * scratch_[l_col_idx_[p]];
            }
            scratch_[i] = sum * diag_inv_[i];
        }
    }

    // Backward triangular solve: L^T * z = y (reverse wavefront levels)
    for (int32_t lvl = num_levels - 1; lvl >= 0; --lvl) {
        const int32_t start = level_ptr_[lvl];
        const int32_t end = level_ptr_[lvl + 1];
        #pragma omp parallel for schedule(static) if(end - start > 64)
        for (int32_t idx = start; idx < end; ++idx) {
            int32_t i = level_rows_[idx];
            // Gather contributions from rows j > i in later levels
            float sum = scratch_[i];
            scratch_[i] = sum * diag_inv_[i];
        }
        // Scatter updates to earlier rows safely per level
        for (int32_t idx = start; idx < end; ++idx) {
            int32_t i = level_rows_[idx];
            float zi = scratch_[i];
            for (int32_t p = l_row_ptr_[i]; p < l_row_ptr_[i + 1]; ++p) {
                scratch_[l_col_idx_[p]] -= l_val_[p] * zi;
            }
        }
    }

    #pragma omp parallel for schedule(static)
    for (int32_t i = 0; i < n_; ++i) {
        z[i] = static_cast<double>(scratch_[i]);
    }
}

size_t ParallelIC0Preconditioner::memory_bytes() const noexcept {
    return l_row_ptr_.size() * sizeof(int32_t) +
           l_col_idx_.size() * sizeof(int32_t) +
           l_val_.size() * sizeof(float) +
           diag_inv_.size() * sizeof(float);
}

// --- 3. Smoothed-Aggregation Algebraic Multigrid (FP32 Hierarchy) ---
CsrMatrix<float> AlgebraicMultigridPreconditioner::convert_to_fp32(const CsrMatrix<double>& A64) {
    std::vector<float> vals(A64.values.size());
    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < vals.size(); ++i) vals[i] = static_cast<float>(A64.values[i]);
    return CsrMatrix<float>(A64.rows, A64.cols, A64.row_ptr, A64.col_idx, std::move(vals));
}

CsrMatrix<float> AlgebraicMultigridPreconditioner::build_aggregation_prolongator(const CsrMatrix<float>& A) {
    const int32_t n = A.rows;
    std::vector<int32_t> agg(n, -1);
    int32_t num_aggs = 0;

    // Greedy strength-of-connection aggregation
    for (int32_t i = 0; i < n; ++i) {
        if (agg[i] != -1) continue;
        int32_t id = num_aggs++;
        agg[i] = id;
        float diag = 1.0f;
        for (int32_t p = A.row_ptr[i]; p < A.row_ptr[i + 1]; ++p) {
            if (A.col_idx[p] == i) { diag = std::abs(A.values[p]); break; }
        }
        for (int32_t p = A.row_ptr[i]; p < A.row_ptr[i + 1]; ++p) {
            int32_t j = A.col_idx[p];
            if (j != i && agg[j] == -1 && std::abs(A.values[p]) >= 0.08f * diag) {
                agg[j] = id;
            }
        }
    }

    // Unsmoothed aggregation limits fill in the Galerkin products.
    std::vector<int32_t> rp(n+1);
    for(int32_t i=0;i<=n;i++)rp[i]=i;
    return CsrMatrix<float>(n,num_aggs,std::move(rp),std::move(agg),std::vector<float>(n,1.0f));
}

CsrMatrix<float> AlgebraicMultigridPreconditioner::transpose_csr(const CsrMatrix<float>& A) {
    std::vector<int32_t> rp(A.cols + 1, 0);
    for (int32_t c : A.col_idx) rp[c + 1]++;
    for (int32_t i = 0; i < A.cols; ++i) rp[i + 1] += rp[i];

    std::vector<int32_t> ci(A.nnz());
    std::vector<float> val(A.nnz());
    std::vector<int32_t> cursor = rp;

    for (int32_t i = 0; i < A.rows; ++i) {
        for (int32_t p = A.row_ptr[i]; p < A.row_ptr[i + 1]; ++p) {
int32_t dst = cursor[A.col_idx[p]]++;
ci[dst] = i;
val[dst] = A.values[p];
}
}
return CsrMatrix(A.cols, A.rows, std::move(rp), std::move(ci), std::move(val));
}
CsrMatrix<float> AlgebraicMultigridPreconditioner::galerkin_rap(
const CsrMatrix<float>& R, const CsrMatrix<float>& A, const CsrMatrix<float>& P) {
const int32_t nc = R.rows;
std::vector<int32_t> rp(nc + 1, 0);
std::vector<int32_t> ci;
std::vector<float> val;
std::vector accum(nc, 0.0f);
std::vector<int32_t> cols;
for (int32_t ic = 0; ic < nc; ++ic) {
for (int32_t rp_idx = R.row_ptr[ic]; rp_idx < R.row_ptr[ic + 1]; ++rp_idx) {
int32_t i = R.col_idx[rp_idx];
float r_val = R.values[rp_idx];
for (int32_t ap_idx = A.row_ptr[i]; ap_idx < A.row_ptr[i + 1]; ++ap_idx) {
int32_t j = A.col_idx[ap_idx];
float ra_val = r_val * A.values[ap_idx];
for (int32_t pp_idx = P.row_ptr[j]; pp_idx < P.row_ptr[j + 1]; ++pp_idx) {
int32_t jc = P.col_idx[pp_idx];
if (accum[jc] == 0.0f) cols.push_back(jc);
accum[jc] += ra_val * P.values[pp_idx];
}
}
}
std::sort(cols.begin(), cols.end());
for (int32_t jc : cols) {
if (std::abs(accum[jc]) > 1e-8f) {
ci.push_back(jc);
val.push_back(accum[jc]);
}
accum[jc] = 0.0f;
}
cols.clear();
rp[ic + 1] = static_cast<int32_t>(ci.size());
}
return CsrMatrix(nc, nc, std::move(rp), std::move(ci), std::move(val));
}
void AlgebraicMultigridPreconditioner::setup(const LinearOperator& op, BackendTarget) {
levels_.clear();
std::shared_ptr<const CsrMatrix<double>> owned_csr;
const CsrMatrix<double>* A64 = nullptr;
if (op.kind() == OperatorKind::SparseCSR) {
A64 = &static_cast<const CsrOperator&>(op).matrix();
} else {
owned_csr = static_cast<const MatrixFreeLaplacian3D&>(op).materialize_csr();
A64 = owned_csr.get();
}
Level fine;
fine.A = convert_to_fp32(*A64);
levels_.push_back(std::move(fine));
for (int l = 0; l < max_levels_ - 1; ++l) {
Level& curr = levels_.back();
const int32_t n = curr.A.rows;
curr.inv_diag.resize(n, 1.0f);
curr.x.assign(n, 0.0f);
curr.b.assign(n, 0.0f);
curr.r.assign(n, 0.0f);
#pragma omp parallel for schedule(static)
for (int32_t i = 0; i < n; ++i) {
float d = 1.0f;
for (int32_t p = curr.A.row_ptr[i]; p < curr.A.row_ptr[i + 1]; ++p) {
if (curr.A.col_idx[p] == i) { d = curr.A.values[p]; break; }
}
curr.inv_diag[i] = std::abs(d) > 1e-20f ? (1.0f / d) : 1.0f;
}
if (n <= min_coarse_) break;
curr.P = build_aggregation_prolongator(curr.A);
if (curr.P.cols >= static_cast<int32_t>(0.85 * n)) break; // Stop if coarsening stalls
curr.R = transpose_csr(curr.P);
Level next;
next.A = galerkin_rap(curr.R, curr.A, curr.P);
levels_.push_back(std::move(next));
}
// Initialize coarsest level buffers
Level& coarsest = levels_.back();
const int32_t nc = coarsest.A.rows;
coarsest.inv_diag.resize(nc, 1.0f);
coarsest.x.assign(nc, 0.0f);
coarsest.b.assign(nc, 0.0f);
coarsest.r.assign(nc, 0.0f);
for (int32_t i = 0; i < nc; ++i) {
float d = 1.0f;
for (int32_t p = coarsest.A.row_ptr[i]; p < coarsest.A.row_ptr[i + 1]; ++p) {
if (coarsest.A.col_idx[p] == i) { d = coarsest.A.values[p]; break; }
}
coarsest.inv_diag[i] = std::abs(d) > 1e-20f ? (1.0f / d) : 1.0f;
}
}
void AlgebraicMultigridPreconditioner::v_cycle(size_t lvl) const {
auto& L = const_cast<Level&>(levels_[lvl]);
const int32_t n = L.A.rows;
if (lvl + 1 == levels_.size()) {
// Coarsest level solve via 15 damped Jacobi sweeps
std::fill(L.x.begin(), L.x.end(), 0.0f);
for (int s = 0; s < 15; ++s) {
for (int32_t i = 0; i < n; ++i) {
float ax = 0.0f;
for (int32_t p = L.A.row_ptr[i]; p < L.A.row_ptr[i + 1]; ++p) {
ax += L.A.values[p] * L.x[L.A.col_idx[p]];
}
L.r[i] = L.b[i] - ax;
}
for (int32_t i = 0; i < n; ++i) {
L.x[i] += 0.7f * L.inv_diag[i] * L.r[i];
}
}
return;
}
// Pre-smoothing (Weighted Jacobi, omega = 0.7)
std::fill(L.x.begin(), L.x.end(), 0.0f);
for (int s = 0; s < smooth_sweeps_; ++s) {
#pragma omp parallel for schedule(static) if(n > 2048)
for (int32_t i = 0; i < n; ++i) {
float ax = 0.0f;
for (int32_t p = L.A.row_ptr[i]; p < L.A.row_ptr[i + 1]; ++p) {
ax += L.A.values[p] * L.x[L.A.col_idx[p]];
}
L.r[i] = L.b[i] - ax;
}
#pragma omp parallel for schedule(static) if(n > 2048)
for (int32_t i = 0; i < n; ++i) {
L.x[i] += 0.7f * L.inv_diag[i] * L.r[i];
}
}
// Compute residual r = b - A*x
#pragma omp parallel for schedule(static) if(n > 2048)
for (int32_t i = 0; i < n; ++i) {
float ax = 0.0f;
for (int32_t p = L.A.row_ptr[i]; p < L.A.row_ptr[i + 1]; ++p) {
ax += L.A.values[p] * L.x[L.A.col_idx[p]];
}
L.r[i] = L.b[i] - ax;
}
// Restrict b_coarse = R * r
auto& Next = const_cast<Level&>(levels_[lvl + 1]);
const int32_t nc = L.R.rows;
#pragma omp parallel for schedule(static) if(nc > 1024)
for (int32_t ic = 0; ic < nc; ++ic) {
float sum = 0.0f;
for (int32_t p = L.R.row_ptr[ic]; p < L.R.row_ptr[ic + 1]; ++p) {
sum += L.R.values[p] * L.r[L.R.col_idx[p]];
}
Next.b[ic] = sum;
}
// Recurse
v_cycle(lvl + 1);
// Prolongate x += P * x_coarse
#pragma omp parallel for schedule(static) if(n > 2048)
for (int32_t i = 0; i < n; ++i) {
float corr = 0.0f;
for (int32_t p = L.P.row_ptr[i]; p < L.P.row_ptr[i + 1]; ++p) {
corr += L.P.values[p] * Next.x[L.P.col_idx[p]];
}
L.x[i] += corr;
}
// Post-smoothing
for (int s = 0; s < smooth_sweeps_; ++s) {
#pragma omp parallel for schedule(static) if(n > 2048)
for (int32_t i = 0; i < n; ++i) {
float ax = 0.0f;
for (int32_t p = L.A.row_ptr[i]; p < L.A.row_ptr[i + 1]; ++p) {
ax += L.A.values[p] * L.x[L.A.col_idx[p]];
}
L.r[i] = L.b[i] - ax;
}
#pragma omp parallel for schedule(static) if(n > 2048)
for (int32_t i = 0; i < n; ++i) {
L.x[i] += 0.7f * L.inv_diag[i] * L.r[i];
}
}
}
void AlgebraicMultigridPreconditioner::apply(std::span<const double> r, std::span<double> z, BackendTarget) const {
auto& fine = const_cast<Level&>(levels_[0]);
const int32_t n = fine.A.rows;
#pragma omp parallel for schedule(static)
for (int32_t i = 0; i < n; ++i) fine.b[i] = static_cast<float>(r[i]);
v_cycle(0);
#pragma omp parallel for schedule(static)
for (int32_t i = 0; i < n; ++i) z[i] = static_cast<double>(fine.x[i]);
}
size_t AlgebraicMultigridPreconditioner::memory_bytes() const noexcept {
size_t total = 0;
for (const auto& L : levels_) {
total += L.A.tracked_bytes + L.P.tracked_bytes + L.R.tracked_bytes +
(L.inv_diag.size() + L.x.size() + L.b.size() + L.r.size()) * sizeof(float);
}
return total;
}
} // namespace mtb::linalg
