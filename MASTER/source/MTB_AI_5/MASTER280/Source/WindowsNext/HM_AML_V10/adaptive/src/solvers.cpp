#include "mtb/linalg/solvers.hpp"
#include "mtb/linalg/hip_backend.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace mtb::linalg {

BackendTarget AdaptiveSolver::resolve_backend() const {
    if (config_.backend == BackendTarget::CpuOpenMP) return BackendTarget::CpuOpenMP;
#if defined(MTB_HAS_HIP) && MTB_HAS_HIP && defined(MTB_AML_SOLVER_HIP)
    if (hip::is_available()) return BackendTarget::HipRadeon;
#endif
    return BackendTarget::CpuOpenMP;
}

PrecondKind AdaptiveSolver::select_optimal_preconditioner(const LinearOperator& op) const {
    if (config_.precond != PrecondKind::Auto) return config_.precond;

    const int32_t n = op.rows();
    // Regime 1: Matrix-free 3D Laplacian uses Jacobi to preserve zero-matrix-memory footprint
    if (op.kind() == OperatorKind::MatrixFreeLaplacian3D) {
        return PrecondKind::Jacobi;
    }

    const auto& mat = static_cast<const CsrOperator&>(op).matrix();
    const double diag_dom = mat.min_diagonal_dominance();

    // Regime 2: Strongly diagonally dominant systems converge rapidly with Jacobi
    if (diag_dom > 1.25) {
        return PrecondKind::Jacobi;
    }

    // Regime 3: Large-scale (>= 250k unknowns) or poorly conditioned -> AMG
    if (n >= 250000 || diag_dom < 0.95) {
        return PrecondKind::AlgebraicMultigrid;
    }

    // Regime 4: Medium-scale sparse systems -> Level-Scheduled Parallel IC(0)
    return PrecondKind::ParallelIC0;
}

void AdaptiveSolver::setup_preconditioner(const LinearOperator& op) {
    cached_.reset();
    active_backend_ = resolve_backend();
    PrecondKind chosen = select_optimal_preconditioner(op);

    switch (chosen) {
        case PrecondKind::Jacobi:
            precond_ = std::make_shared<JacobiPreconditioner>();
            break;
        case PrecondKind::ParallelIC0:
            precond_ = std::make_shared<ParallelIC0Preconditioner>();
            break;
        case PrecondKind::AlgebraicMultigrid:
            precond_ = std::make_shared<AlgebraicMultigridPreconditioner>();
            break;
        case PrecondKind::None:
        case PrecondKind::Auto:
            precond_.reset();
            break;
    }

    if (precond_) {
        precond_->setup(op, active_backend_);
        cached_=op.identity();
    }
}

int AdaptiveSolver::run_pcg_cycle(const LinearOperator& op,
                                  std::span<const double> rhs,
                                  std::span<double> dx,
                                  double rel_tol,
                                  double abs_tol,
                                  int max_iters) {
    const int32_t n = op.rows();
    std::vector<double> r(rhs.begin(), rhs.end());
    std::vector<double> z(n, 0.0);
    std::vector<double> p(n, 0.0);
    std::vector<double> Ap(n, 0.0);
    std::fill(dx.begin(), dx.end(), 0.0);

    const double r0_norm = l2_norm(r);
    if (r0_norm <= abs_tol) return 0;
    const double target = std::max(abs_tol, rel_tol * r0_norm);

    if (precond_) precond_->apply(r, z, active_backend_);
    else std::copy(r.begin(), r.end(), z.begin());

    std::copy(z.begin(), z.end(), p.begin());
    double rz_old = dot_product(r, z);

    int iter = 0;
    for (; iter < max_iters; ++iter) {
        op.apply(p, Ap, active_backend_);
        const double pAp = dot_product(p, Ap);
        if (!(pAp>0) || !(rz_old>0) || !std::isfinite(pAp) || !std::isfinite(rz_old)) throw std::runtime_error("PCG breakdown");

        const double alpha = rz_old / pAp;
        axpy(alpha, p, dx);
        axpy(-alpha, Ap, r);

        const double r_norm = l2_norm(r);
        if (r_norm <= target) {
            ++iter;
            break;
        }

        if (precond_) precond_->apply(r, z, active_backend_);
        else std::copy(r.begin(), r.end(), z.begin());

        const double rz_new = dot_product(r, z);
        if (rz_old == 0) break;
        const double beta = rz_new / rz_old;
        xpay(z, beta, p);
        rz_old = rz_new;
    }
    return iter;
}

SolveStats AdaptiveSolver::solve(const LinearOperator& op,
                                 std::span<const double> b,
                                 std::span<double> x) {
    SolveStats stats{};
    if(b.size()!=size_t(op.rows()) || x.size()!=b.size() || !config_.verify_true_residual || !(config_.rel_tol>0) || !std::isfinite(config_.rel_tol) || !(config_.abs_tol>=0) || !std::isfinite(config_.abs_tol) || config_.max_iters<=0 || config_.backend==BackendTarget::HipRadeon)throw std::invalid_argument("Invalid CPU solve or disabled residual verification");
    for(double v:b)if(!std::isfinite(v))throw std::invalid_argument("nonfinite b");
    for(double v:x)if(!std::isfinite(v))throw std::invalid_argument("nonfinite x");
    const int32_t n = op.rows();

    auto t_setup0 = std::chrono::steady_clock::now();
    if (!precond_ || cached_.lock()!=op.identity()) {
        setup_preconditioner(op);
    }
    auto t_setup1 = std::chrono::steady_clock::now();
    stats.setup_ms = std::chrono::duration<double, std::milli>(t_setup1 - t_setup0).count();
    stats.backend_used = active_backend_;
    stats.precond_used = selected_preconditioner();

    auto t_solve0 = std::chrono::steady_clock::now();
    std::vector<double> true_r(n, 0.0);
    std::vector<double> dx(n, 0.0);

    const double b_norm = l2_norm(b);
    const double abs_target = std::max(config_.abs_tol, config_.rel_tol * b_norm);
    if(!std::isfinite(abs_target)) throw std::invalid_argument("nonfinite target");

    // Compute initial true residual r = b - A * x
    op.apply(x, true_r, active_backend_);
    #pragma omp parallel for schedule(static)
    for (int32_t i = 0; i < n; ++i) true_r[i] = b[i] - true_r[i];

    stats.initial_true_residual = l2_norm(true_r);
    stats.final_true_residual = stats.initial_true_residual;

    if (stats.initial_true_residual <= abs_target) {
        stats.converged = true;
        return stats;
    }

    // Outer FP64 Iterative Refinement Loop wrapping Mixed-Precision PCG
    const int max_ir_cycles = config_.use_mixed_precision ? 4 : 1;
    for (int cycle = 0; cycle < max_ir_cycles; ++cycle) {
        stats.refinement_cycles++;
        int remaining_iters = config_.max_iters - stats.iterations;
        if (remaining_iters <= 0) break;

        int iters = run_pcg_cycle(op, true_r, dx, config_.rel_tol, abs_target, remaining_iters);
        stats.iterations += iters;

        // Accumulate correction in FP64: x = x + dx
        axpy(1.0, dx, x);

        if (config_.verify_true_residual) {
            op.apply(x, true_r, active_backend_);
            #pragma omp parallel for schedule(static)
            for (int32_t i = 0; i < n; ++i) true_r[i] = b[i] - true_r[i];
            stats.final_true_residual = l2_norm(true_r);

            if (stats.final_true_residual <= abs_target) {
                stats.converged = true;
                break;
            }
        } else {
            stats.converged = true;
            break;
        }
    }

    auto t_solve1 = std::chrono::steady_clock::now();
    stats.solve_ms = std::chrono::duration<double, std::milli>(t_solve1 - t_solve0).count();
    stats.peak_uma_bytes = UmaMemoryBudget::global().peak();
    return stats;
}

} // namespace mtb::linalg
