#pragma once
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace mtb::linalg {

enum class BackendTarget { Auto, CpuOpenMP, HipRadeon };
enum class OperatorKind { SparseCSR, MatrixFreeLaplacian3D };
enum class PrecondKind { Auto, None, Jacobi, ParallelIC0, AlgebraicMultigrid };

struct SolveStats {
    bool converged = false;
    int iterations = 0;
    int refinement_cycles = 0;
    double initial_true_residual = 0.0;
    double final_true_residual = 0.0;
    double setup_ms = 0.0;
    double solve_ms = 0.0;
    size_t peak_uma_bytes = 0;
    BackendTarget backend_used = BackendTarget::CpuOpenMP;
    PrecondKind precond_used = PrecondKind::None;
};

struct SolverConfig {
    BackendTarget backend = BackendTarget::Auto;
    PrecondKind precond = PrecondKind::Auto;
    double rel_tol = 1e-8;
    double abs_tol = 1e-12;
    int max_iters = 1000;
    bool use_mixed_precision = true;     // FP32 preconditioner / inner IR + FP64 outer PCG
    bool verify_true_residual = true;    // Explicit ||b - A*x||_2 / ||b||_2 check
    size_t uma_budget_bytes = 24ULL * 1024ULL * 1024ULL * 1024ULL; // 24 GB cap of 32 GB UMA
};

// Thread-safe UMA Memory Budget Tracker
class UmaMemoryBudget {
public:
    explicit UmaMemoryBudget(size_t limit_bytes = 24ULL * 1024ULL * 1024ULL * 1024ULL)
        : limit_(limit_bytes) {}

    void set_limit(size_t limit_bytes) noexcept { limit_.store(limit_bytes); }
    [[nodiscard]] size_t limit() const noexcept { return limit_.load(); }
    [[nodiscard]] size_t current() const noexcept { return current_.load(); }
    [[nodiscard]] size_t peak() const noexcept { return peak_.load(); }

    void allocate(size_t bytes) {
        size_t next = current_.fetch_add(bytes) + bytes;
        if (next > limit_.load()) {
            current_.fetch_sub(bytes);
            throw std::runtime_error("MTB UMA Memory Budget Exceeded: requested " +
                                     std::to_string(bytes) + " bytes.");
        }
        size_t prev_peak = peak_.load();
        while (next > prev_peak && !peak_.compare_exchange_weak(prev_peak, next)) {}
    }

    void release(size_t bytes) noexcept {
        current_.fetch_sub(bytes);
    }

    static UmaMemoryBudget& global() {
        static UmaMemoryBudget instance;
        return instance;
    }

private:
    std::atomic<size_t> limit_;
    std::atomic<size_t> current_{0};
    std::atomic<size_t> peak_{0};
};

// Compressed Sparse Row (CSR) Matrix with UMA accounting
template <typename Real = double>
struct CsrMatrix {
    int32_t rows = 0;
    int32_t cols = 0;
    std::vector<int32_t> row_ptr;
    std::vector<int32_t> col_idx;
    std::vector<Real> values;
    size_t tracked_bytes = 0;

    CsrMatrix() = default;
    CsrMatrix(int32_t r, int32_t c, std::vector<int32_t> rp,
              std::vector<int32_t> ci, std::vector<Real> val)
        : rows(r), cols(c), row_ptr(std::move(rp)),
          col_idx(std::move(ci)), values(std::move(val)) {
        tracked_bytes = row_ptr.size() * sizeof(int32_t) +
                        col_idx.size() * sizeof(int32_t) +
                        values.size() * sizeof(Real);
        UmaMemoryBudget::global().allocate(tracked_bytes);
    }

    ~CsrMatrix() {
        if (tracked_bytes > 0) UmaMemoryBudget::global().release(tracked_bytes);
    }

    CsrMatrix& operator=(CsrMatrix&& other) noexcept {
        if (this != &other) {
            CsrMatrix tmp(std::move(other));
            std::swap(rows,tmp.rows); std::swap(cols,tmp.cols);
            row_ptr.swap(tmp.row_ptr); col_idx.swap(tmp.col_idx); values.swap(tmp.values);
            std::swap(tracked_bytes,tmp.tracked_bytes);
        }
        return *this;
    }
    CsrMatrix(const CsrMatrix&) = delete;
    CsrMatrix& operator=(const CsrMatrix&) = delete;
    CsrMatrix(CsrMatrix&& other) noexcept
        : rows(other.rows), cols(other.cols), row_ptr(std::move(other.row_ptr)),
          col_idx(std::move(other.col_idx)), values(std::move(other.values)),
          tracked_bytes(other.tracked_bytes) {
        other.tracked_bytes = 0;
    }

    [[nodiscard]] int64_t nnz() const noexcept { return static_cast<int64_t>(values.size()); }
    [[nodiscard]] double avg_nnz_per_row() const noexcept {
        return rows > 0 ? static_cast<double>(nnz()) / rows : 0.0;
    }

    // Estimate diagonal dominance ratio min(|A_ii| / sum_{j!=i} |A_ij|)
    [[nodiscard]] double min_diagonal_dominance() const;
};

// Abstract Linear Operator (supports CSR and Matrix-Free Stencils)
class LinearOperator {
    std::shared_ptr<const int> identity_=std::make_shared<const int>(0);
public:
    auto identity() const {return identity_;}
    LinearOperator()=default; LinearOperator(const LinearOperator&)=delete; LinearOperator& operator=(const LinearOperator&)=delete;
public:
    virtual ~LinearOperator() = default;
    [[nodiscard]] virtual int32_t rows() const noexcept = 0;
    [[nodiscard]] virtual OperatorKind kind() const noexcept = 0;
    virtual void apply(std::span<const double> x, std::span<double> y, BackendTarget backend) const = 0;
    virtual void extract_diagonal(std::span<double> diag) const = 0;
};

class CsrOperator final : public LinearOperator {
public:
    explicit CsrOperator(std::shared_ptr<const CsrMatrix<double>> mat) : mat_(std::move(mat)) {
        if (!mat_) throw std::invalid_argument("null CSR");
        auto& a=*mat_;
        if(a.rows<1 || a.rows!=a.cols || a.row_ptr.size()!=size_t(a.rows)+1 ||
           a.row_ptr.front()!=0 || a.col_idx.size()!=a.values.size() ||
           a.row_ptr.back()!=a.nnz()) throw std::invalid_argument("invalid CSR");
        for(int i=0;i<a.rows;++i){
            if(a.row_ptr[i+1]<a.row_ptr[i] || a.row_ptr[i+1]>a.nnz())throw std::invalid_argument("row offsets");
            int last=-1; bool diag=false;
            for(int j=a.row_ptr[i];j<a.row_ptr[i+1];++j){
                int c=a.col_idx[j];
                if(c<=last || c>=a.cols || !std::isfinite(a.values[j]))throw std::invalid_argument("sorted finite CSR required");
                if(c==i) diag=a.values[j]>0;
                last=c;
            }
            if(!diag)throw std::invalid_argument("positive diagonal required");
        }
    }
    [[nodiscard]] int32_t rows() const noexcept override { return mat_->rows; }
    [[nodiscard]] OperatorKind kind() const noexcept override { return OperatorKind::SparseCSR; }
    [[nodiscard]] const CsrMatrix<double>& matrix() const noexcept { return *mat_; }
    void apply(std::span<const double> x, std::span<double> y, BackendTarget backend) const override;
    void extract_diagonal(std::span<double> diag) const override;

private:
    std::shared_ptr<const CsrMatrix<double>> mat_;
};

// Matrix-Free 3D Variable-Coefficient / Anisotropic 7-Point Laplacian (Zero Matrix Storage)
class MatrixFreeLaplacian3D final : public LinearOperator {
public:
    MatrixFreeLaplacian3D(int32_t nx, int32_t ny, int32_t nz,
                          double hx = 1.0, double hy = 1.0, double hz = 1.0)
        : nx_(nx), ny_(ny), nz_(nz),
          cx_(1.0 / (hx * hx)), cy_(1.0 / (hy * hy)), cz_(1.0 / (hz * hz)) {
        if(nx<=0||ny<=0||nz<=0||nx>INT32_MAX/7/ny/nz||!(hx>0&&hy>0&&hz>0&&cx_>0&&cy_>0&&cz_>0)||
           !std::isfinite(2*(cx_+cy_+cz_)))throw std::invalid_argument("invalid grid");
    }

    [[nodiscard]] int32_t rows() const noexcept override { return nx_ * ny_ * nz_; }
    [[nodiscard]] OperatorKind kind() const noexcept override { return OperatorKind::MatrixFreeLaplacian3D; }
    [[nodiscard]] int32_t nx() const noexcept { return nx_; }
    [[nodiscard]] int32_t ny() const noexcept { return ny_; }
    [[nodiscard]] int32_t nz() const noexcept { return nz_; }

    void apply(std::span<const double> x, std::span<double> y, BackendTarget backend) const override;
    void extract_diagonal(std::span<double> diag) const override;

    // Assemble explicit CSR if AMG or IC(0) setup is explicitly requested
    [[nodiscard]] std::shared_ptr<CsrMatrix<double>> materialize_csr() const;

private:
    int32_t nx_, ny_, nz_;
    double cx_, cy_, cz_;
};

// BLAS-1 Primitives & True Residual Verification
double dot_product(std::span<const double> a, std::span<const double> b);
double l2_norm(std::span<const double> v);
void axpy(double alpha, std::span<const double> x, std::span<double> y);
void xpay(std::span<const double> x, double beta, std::span<double> y);
double compute_true_residual_norm(const LinearOperator& A,
                                  std::span<const double> x,
                                  std::span<const double> b,
                                  std::span<double> scratch,
                                  BackendTarget backend);

} // namespace mtb::linalg
