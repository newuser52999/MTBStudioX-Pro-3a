#pragma once
#include "core.hpp"
#include "preconditioners.hpp"
#include <memory>

namespace mtb::linalg {

class AdaptiveSolver {
public:
    explicit AdaptiveSolver(SolverConfig config = {}) : config_(config) {
        UmaMemoryBudget::global().set_limit(config_.uma_budget_bytes);
    }

    // Build and cache a reusable preconditioner (amortizes setup across time steps)
    void setup_preconditioner(const LinearOperator& op);

    // Solve A * x = b using PCG + Mixed-Precision Iterative Refinement + True Residual Check
    SolveStats solve(const LinearOperator& op,
                     std::span<const double> b,
                     std::span<double> x);

    [[nodiscard]] PrecondKind selected_preconditioner() const noexcept {
        return precond_ ? precond_->kind() : PrecondKind::None;
    }

private:
    SolverConfig config_;
    BackendTarget active_backend_ = BackendTarget::CpuOpenMP;
    std::shared_ptr<Preconditioner> precond_;
    std::weak_ptr<const int> cached_;

    BackendTarget resolve_backend() const;
    PrecondKind select_optimal_preconditioner(const LinearOperator& op) const;

    int run_pcg_cycle(const LinearOperator& op,
                      std::span<const double> rhs,
                      std::span<double> dx,
                      double rel_tol,
                      double abs_tol,
                      int max_iters);
};

} // namespace mtb::linalg
