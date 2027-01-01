#include "mtb/linalg/core.hpp"
#include "mtb/linalg/hip_backend.hpp"
#include <algorithm>

namespace mtb::linalg {

template <typename Real>
double CsrMatrix<Real>::min_diagonal_dominance() const {
    double min_ratio = 1e9;
    #pragma omp parallel for reduction(min : min_ratio)
    for (int32_t i = 0; i < rows; ++i) {
        double diag = 0.0;
        double off = 0.0;
        for (int32_t idx = row_ptr[i]; idx < row_ptr[i + 1]; ++idx) {
            if (col_idx[idx] == i) diag = std::abs(static_cast<double>(values[idx]));
            else off += std::abs(static_cast<double>(values[idx]));
        }
        if (off > 0.0) {
            min_ratio = std::min(min_ratio, diag / off);
        }
    }
    return min_ratio;
}
template double CsrMatrix<double>::min_diagonal_dominance() const;
template double CsrMatrix<float>::min_diagonal_dominance() const;

void CsrOperator::apply(std::span<const double> x, std::span<double> y, BackendTarget backend) const {
#if defined(MTB_HAS_HIP) && MTB_HAS_HIP && defined(MTB_AML_SOLVER_HIP)
    if (backend == BackendTarget::HipRadeon && hip::is_available()) {
        hip::spmv_csr_uma(mat_->rows, mat_->row_ptr.data(), mat_->col_idx.data(),
                          mat_->values.data(), x.data(), y.data());
        return;
    }
#endif
    (void)backend;
    const int32_t n = mat_->rows;
    const auto* rp = mat_->row_ptr.data();
    const auto* ci = mat_->col_idx.data();
    const auto* val = mat_->values.data();
    const auto* xp = x.data();
    auto* yp = y.data();

    #pragma omp parallel for schedule(static)
    for (int32_t i = 0; i < n; ++i) {
        double sum = 0.0;
        for (int32_t idx = rp[i]; idx < rp[i + 1]; ++idx) {
            sum += val[idx] * xp[ci[idx]];
        }
        yp[i] = sum;
    }
}

void CsrOperator::extract_diagonal(std::span<double> diag) const {
    const int32_t n = mat_->rows;
    #pragma omp parallel for schedule(static)
    for (int32_t i = 0; i < n; ++i) {
        double d = 1.0;
        for (int32_t idx = mat_->row_ptr[i]; idx < mat_->row_ptr[i + 1]; ++idx) {
            if (mat_->col_idx[idx] == i) {
                d = mat_->values[idx];
                break;
            }
        }
        diag[i] = d;
    }
}

void MatrixFreeLaplacian3D::apply(std::span<const double> x, std::span<double> y, BackendTarget backend) const {
#if defined(MTB_HAS_HIP) && MTB_HAS_HIP && defined(MTB_AML_SOLVER_HIP)
    if (backend == BackendTarget::HipRadeon && hip::is_available()) {
        hip::laplacian3d_uma(nx_, ny_, nz_, cx_, cy_, cz_, x.data(), y.data());
        return;
    }
#endif
    (void)backend;
    const int32_t stride_y = nx_;
    const int32_t stride_z = nx_ * ny_;
    const double center_w = 2.0 * (cx_ + cy_ + cz_);
    const double* xp = x.data();
    double* yp = y.data();

    #pragma omp parallel for collapse(2) schedule(static)
    for (int32_t z = 0; z < nz_; ++z) {
        for (int32_t y_idx = 0; y_idx < ny_; ++y_idx) {
            const int32_t row_base = z * stride_z + y_idx * stride_y;
            for (int32_t x_idx = 0; x_idx < nx_; ++x_idx) {
                const int32_t idx = row_base + x_idx;
                double sum = center_w * xp[idx];
                if (x_idx > 0)       sum -= cx_ * xp[idx - 1];
                if (x_idx + 1 < nx_) sum -= cx_ * xp[idx + 1];
                if (y_idx > 0)       sum -= cy_ * xp[idx - stride_y];
                if (y_idx + 1 < ny_) sum -= cy_ * xp[idx + stride_y];
                if (z > 0)           sum -= cz_ * xp[idx - stride_z];
                if (z + 1 < nz_)     sum -= cz_ * xp[idx + stride_z];
                yp[idx] = sum;
            }
        }
    }
}

void MatrixFreeLaplacian3D::extract_diagonal(std::span<double> diag) const {
    const double center_w = 2.0 * (cx_ + cy_ + cz_);
    std::fill(diag.begin(), diag.end(), center_w);
}

std::shared_ptr<CsrMatrix<double>> MatrixFreeLaplacian3D::materialize_csr() const {
    const int32_t n = rows();
    const int32_t stride_y = nx_;
    const int32_t stride_z = nx_ * ny_;
    const double center_w = 2.0 * (cx_ + cy_ + cz_);

    std::vector<int32_t> row_ptr(n + 1, 0);
    std::vector<int32_t> col_idx;
    std::vector<double> values;
    col_idx.reserve(static_cast<size_t>(n) * 7);
    values.reserve(static_cast<size_t>(n) * 7);

    for (int32_t z = 0; z < nz_; ++z) {
        for (int32_t y = 0; y < ny_; ++y) {
            for (int32_t x = 0; x < nx_; ++x) {
                int32_t idx = z * stride_z + y * stride_y + x;
                if (z > 0)           { col_idx.push_back(idx - stride_z); values.push_back(-cz_); }
                if (y > 0)           { col_idx.push_back(idx - stride_y); values.push_back(-cy_); }
                if (x > 0)           { col_idx.push_back(idx - 1);        values.push_back(-cx_); }
                col_idx.push_back(idx);
                values.push_back(center_w);
                if (x + 1 < nx_)     { col_idx.push_back(idx + 1);        values.push_back(-cx_); }
                if (y + 1 < ny_)     { col_idx.push_back(idx + stride_y); values.push_back(-cy_); }
                if (z + 1 < nz_)     { col_idx.push_back(idx + stride_z); values.push_back(-cz_); }
                row_ptr[idx + 1] = static_cast<int32_t>(col_idx.size());
            }
        }
    }
    return std::make_shared<CsrMatrix<double>>(n, n, std::move(row_ptr), std::move(col_idx), std::move(values));
}

double dot_product(std::span<const double> a, std::span<const double> b) {
    const size_t n = a.size();
    double sum = 0.0;
    #pragma omp parallel for reduction(+ : sum) schedule(static)
    for (size_t i = 0; i < n; ++i) {
        sum += a[i] * b[i];
    }
    return sum;
}

double l2_norm(std::span<const double> v) {
    return std::sqrt(dot_product(v, v));
}

void axpy(double alpha, std::span<const double> x, std::span<double> y) {
    const size_t n = x.size();
    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < n; ++i) {
        y[i] += alpha * x[i];
    }
}

void xpay(std::span<const double> x, double beta, std::span<double> y) {
    const size_t n = x.size();
    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < n; ++i) {
        y[i] = x[i] + beta * y[i];
    }
}

double compute_true_residual_norm(const LinearOperator& A,
                                  std::span<const double> x,
                                  std::span<const double> b,
                                  std::span<double> scratch,
                                  BackendTarget backend) {
    A.apply(x, scratch, backend);
    const size_t n = b.size();
    double sum_sq = 0.0;
    #pragma omp parallel for reduction(+ : sum_sq) schedule(static)
    for (size_t i = 0; i < n; ++i) {
        double diff = b[i] - scratch[i];
        sum_sq += diff * diff;
    }
    return std::sqrt(sum_sq);
}

} // namespace mtb::linalg
