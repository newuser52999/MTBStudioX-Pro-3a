#pragma once
#include "core.hpp"
#include <memory>
#include <vector>

namespace mtb::linalg {

// Reusable Preconditioner Interface (can be cached across Newton / time steps)
class Preconditioner {
public:
    virtual ~Preconditioner() = default;
    [[nodiscard]] virtual PrecondKind kind() const noexcept = 0;
    virtual void setup(const LinearOperator& op, BackendTarget backend) = 0;
    virtual void apply(std::span<const double> r, std::span<double> z, BackendTarget backend) const = 0;
    [[nodiscard]] virtual size_t memory_bytes() const noexcept = 0;
};

// 1. Diagonal Jacobi Preconditioner (Works on both Matrix-Free & CSR)
class JacobiPreconditioner final : public Preconditioner {
public:
    [[nodiscard]] PrecondKind kind() const noexcept override { return PrecondKind::Jacobi; }
    void setup(const LinearOperator& op, BackendTarget backend) override;
    void apply(std::span<const double> r, std::span<double> z, BackendTarget backend) const override;
    [[nodiscard]] size_t memory_bytes() const noexcept override { return inv_diag_.size() * sizeof(double); }

private:
    std::vector<double> inv_diag_;
};

// 2. Level-Scheduled Parallel Incomplete Cholesky IC(0) with Automatic Diagonal Shift
class ParallelIC0Preconditioner final : public Preconditioner {
public:
    explicit ParallelIC0Preconditioner(double initial_shift = 1e-4) : initial_shift_(initial_shift) {}
    [[nodiscard]] PrecondKind kind() const noexcept override { return PrecondKind::ParallelIC0; }
    void setup(const LinearOperator& op, BackendTarget backend) override;
    void apply(std::span<const double> r, std::span<double> z, BackendTarget backend) const override;
    [[nodiscard]] size_t memory_bytes() const noexcept override;

private:
    double initial_shift_;
    int32_t n_ = 0;
    std::vector<int32_t> l_row_ptr_;
    std::vector<int32_t> l_col_idx_;
    std::vector<float> l_val_;     // Stored in FP32 for half-bandwidth triangular sweeps
    std::vector<float> diag_inv_;
    std::vector<int32_t> level_ptr_;
    std::vector<int32_t> level_rows_;
    mutable std::vector<float> scratch_;

    void build_level_schedule();
};

// 3. Smoothed-Aggregation Algebraic Multigrid (FP32 Hierarchy for Bandwidth Efficiency)
class AlgebraicMultigridPreconditioner final : public Preconditioner {
public:
    AlgebraicMultigridPreconditioner(int max_levels = 10, int32_t min_coarse = 128, int smooth_sweeps = 2)
        : max_levels_(max_levels), min_coarse_(min_coarse), smooth_sweeps_(smooth_sweeps) {}

    [[nodiscard]] PrecondKind kind() const noexcept override { return PrecondKind::AlgebraicMultigrid; }
    void setup(const LinearOperator& op, BackendTarget backend) override;
    void apply(std::span<const double> r, std::span<double> z, BackendTarget backend) const override;
    [[nodiscard]] size_t memory_bytes() const noexcept override;

private:
    struct Level {
        CsrMatrix<float> A;
        CsrMatrix<float> P; // Prolongator
        CsrMatrix<float> R; // Restrictor (P^T)
        std::vector<float> inv_diag;
        std::vector<float> x;
        std::vector<float> b;
        std::vector<float> r;
    };

    int max_levels_;
    int32_t min_coarse_;
    int smooth_sweeps_;
    std::vector<Level> levels_;

    void v_cycle(size_t lvl) const;
    static CsrMatrix<float> convert_to_fp32(const CsrMatrix<double>& A64);
    static CsrMatrix<float> build_aggregation_prolongator(const CsrMatrix<float>& A);
    static CsrMatrix<float> transpose_csr(const CsrMatrix<float>& A);
    static CsrMatrix<float> galerkin_rap(const CsrMatrix<float>& R,
                                         const CsrMatrix<float>& A,
                                         const CsrMatrix<float>& P);
};

} // namespace mtb::linalg
