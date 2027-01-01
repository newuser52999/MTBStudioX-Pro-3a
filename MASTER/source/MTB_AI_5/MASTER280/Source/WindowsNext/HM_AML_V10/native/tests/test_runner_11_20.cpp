// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// Independent C++20 Regression Suite: Modules 11–20
// Emits machine-readable JSON with real wall-clock timings and exact dd [hi, lo] pairs.

#include "mtb/core/scalar_traits.hpp"
#include "mtb/mod01_high_precision.hpp"
#include "mtb/mod02_interval.hpp"
#include "mtb/mod09_autodiff.hpp"
#include "mtb/mod11_pde_solvers.hpp"
#include "mtb/mod12_optimal_transport.hpp"
#include "mtb/mod13_bayesian_inference.hpp"
#include "mtb/mod14_tensor_decomposition.hpp"
#include "mtb/mod15_spectral_wavelets.hpp"
#include "mtb/mod16_stochastic_sim.hpp"
#include "mtb/mod17_numerical_stability.hpp"
#include "mtb/mod18_adaptive_precision.hpp"
#include "mtb/mod19_physical_simulation.hpp"
#include "mtb/mod20_ai_math_verification.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using mtb::math::core::dd_pair_json;
using mtb::math::core::ScalarTraits;
using mtb::math::mod01::dd;
using Clock = std::chrono::steady_clock;

namespace {

struct TestRecord {
    std::string id;
    int module = 0;
    std::string name;
    std::string precisionMode;
    std::string conditioning;
    double error = 0.0;
    double target = 0.0;
    double latencyUs = 0.0;
    bool passed = false;
    std::string notes;
    std::string ddPairJson; // optional exact [hi, lo]
};

std::string fmt_sci(double v) {
    std::ostringstream ss;
    ss << std::scientific << std::setprecision(3) << v;
    return ss.str();
}

std::string json_escape(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '"') o += "\\\"";
        else o += c;
    }
    return o;
}

double elapsed_us(Clock::time_point t0) {
    return std::chrono::duration<double, std::micro>(Clock::now() - t0).count();
}

} // namespace

int main() {
    std::vector<TestRecord> results;
    auto push = [&](TestRecord r) { results.push_back(std::move(r)); };

    // -------------------------------------------------------------------------
    // MODULE 11: Advanced PDE Solvers
    // -------------------------------------------------------------------------
    {
        auto t0 = Clock::now();
        const std::size_t nx = 33; // m = 31 interior
        const dd L(1.0);
        const dd nu = dd(1.0) / dd(10.0);
        const dd dt = dd(1.0) / dd(100.0);
        const std::size_t steps = 20;
        const dd pi = ScalarTraits<dd>::pi();
        const dd dx = L / dd(static_cast<double>(nx - 1));
        std::vector<dd> u0(nx, dd(0.0));
        for (std::size_t i = 1; i < nx - 1; ++i) {
            u0[i] = ScalarTraits<dd>::sin(pi * dd(static_cast<double>(i)) * dx);
        }
        auto sol = mtb::math::mod11::solve_heat_1d_crank_nicolson(u0, L, nu, dt, steps);
        // Exact discrete Crank-Nicolson amplification factor for k=1 Fourier mode
        const dd r = nu * dt / (dx * dx);
        const dd s_half = ScalarTraits<dd>::sin(pi * dx * dd(0.5));
        const dd lam = dd(4.0) * s_half * s_half;
        const dd amp = (dd(1.0) - dd(0.5) * r * lam) / (dd(1.0) + dd(0.5) * r * lam);
        dd amp_k(1.0);
        for (std::size_t k = 0; k < steps; ++k) amp_k = amp_k * amp;

        double max_err = 0.0;
        for (std::size_t i = 1; i < nx - 1; ++i) {
            const dd exact = amp_k * u0[i];
            max_err = std::max(max_err, ScalarTraits<dd>::abs(sol.u[i] - exact).to_double());
        }
        const dd center_val = sol.u[nx / 2];
        push({"M11-HEAT1D-CN-DD", 11, "1D Crank-Nicolson diffusion (dd)", "double-double",
              "discrete mode k=1", max_err, 1e-28, elapsed_us(t0), max_err <= 1e-28,
              "Matches exact discrete CN amplification to " + fmt_sci(max_err),
              dd_pair_json(center_val)});
    }

    {
        auto t0 = Clock::now();
        const std::size_t nx = 21, ny = 21;
        const double pi = ScalarTraits<double>::pi();
        std::vector<double> u0(nx * ny, 0.0);
        for (std::size_t j = 1; j < ny - 1; ++j)
            for (std::size_t i = 1; i < nx - 1; ++i) {
                const double x = static_cast<double>(i) / static_cast<double>(nx - 1);
                const double y = static_cast<double>(j) / static_cast<double>(ny - 1);
                u0[j * nx + i] = std::sin(pi * x) * std::sin(pi * y);
            }
        const double nu = 0.1, dt = 0.02;
        const std::size_t steps = 25;
        auto sol = mtb::math::mod11::solve_heat_2d_adi(u0, nx, ny, 1.0, 1.0, nu, dt, steps);
        const double t_end = dt * static_cast<double>(steps);
        const double decay = std::exp(-2.0 * nu * pi * pi * t_end);
        const double center_err = std::abs(sol.u[(ny / 2) * nx + (nx / 2)] - decay);
        const bool stable = sol.max_energy_ratio <= 1.0 + 1e-12;
        push({"M11-HEAT2D-ADI", 11, "2D Peaceman-Rachford ADI stability", "binary64",
              "r ~ 0.8 (uncond. stable)", center_err, 2e-3, elapsed_us(t0),
              stable && center_err <= 2e-3,
              "max_energy_ratio=" + fmt_sci(sol.max_energy_ratio) + ", center_err=" + fmt_sci(center_err), ""});
    }

    {
        auto t0 = Clock::now();
        const std::size_t n = 128;
        const double pi = ScalarTraits<double>::pi();
        std::vector<double> u0(n);
        for (std::size_t i = 0; i < n; ++i) {
            u0[i] = std::sin(2.0 * pi * static_cast<double>(i) / static_cast<double>(n));
        }
        auto sol = mtb::math::mod11::solve_burgers_1d_rusanov(u0, 1.0, 0.25, 0.45);
        const bool tvd = sol.tv_final <= sol.tv_initial + 1e-12;
        push({"M11-BURGERS-RUSANOV", 11, "1D Burgers FV Rusanov conservation", "binary64",
              "shock formation T=0.25", sol.mass_drift, 1e-13, elapsed_us(t0),
              sol.mass_drift <= 1e-13 && tvd,
              "TV=" + fmt_sci(sol.tv_final) + "<=" + fmt_sci(sol.tv_initial) + ", steps=" + std::to_string(sol.steps), ""});
    }

    {
        auto t0 = Clock::now();
        const std::size_t m = 24;
        const double k_sq = 4.0;
        const double pi = ScalarTraits<double>::pi();
        std::vector<double> rhs(m * m), u_exact(m * m);
        const double h = 1.0 / static_cast<double>(m + 1);
        for (std::size_t j = 0; j < m; ++j)
            for (std::size_t i = 0; i < m; ++i) {
                const double x = static_cast<double>(i + 1) * h;
                const double y = static_cast<double>(j + 1) * h;
                u_exact[j * m + i] = std::sin(pi * x) * std::sin(pi * y);
                rhs[j * m + i] = (k_sq + 2.0 * pi * pi) * u_exact[j * m + i];
            }
        auto sol = mtb::math::mod11::solve_helmholtz_2d_pcg(m, k_sq, rhs, 1e-13, 600);
        push({"M11-HELMHOLTZ-2D-PCG", 11, "2D Helmholtz CSR PCG+IC(0)", "binary64",
              "576 DOF, k^2=4", sol.rel_residual, 1e-13, elapsed_us(t0),
              sol.converged && sol.rel_residual <= 1e-13,
              "iters=" + std::to_string(sol.iterations) + ", rel_res=" + fmt_sci(sol.rel_residual), ""});
    }

    // -------------------------------------------------------------------------
    // MODULE 12: Optimal Transport & Sinkhorn
    // -------------------------------------------------------------------------
    {
        auto t0 = Clock::now();
        const std::vector<dd> a = {dd(1.0) / dd(2.0), dd(3.0) / dd(10.0), dd(1.0) / dd(5.0)};
        const std::vector<dd> b = {dd(1.0) / dd(4.0), dd(1.0) / dd(2.0), dd(1.0) / dd(4.0)};
        const std::vector<dd> x = {dd(0.0), dd(1.0), dd(2.0)};
        const std::vector<dd> y = {dd(1.0) / dd(2.0), dd(3.0) / dd(2.0), dd(5.0) / dd(2.0)};
        std::vector<dd> C(9);
        for (std::size_t i = 0; i < 3; ++i)
            for (std::size_t j = 0; j < 3; ++j)
                C[i * 3 + j] = (x[i] - y[j]) * (x[i] - y[j]);
        const dd eps = dd(1.0) / dd(5.0);
        auto sr = mtb::math::mod12::sinkhorn_log_domain(a, b, C, eps, dd(1e-29), 4000);
        push({"M12-SINKHORN-LOG-DD", 12, "Log-domain Sinkhorn-Knopp (dd)", "double-double",
              "eps=0.2, 3x3 cost", sr.marginal_error.to_double(), 1e-28, elapsed_us(t0),
              sr.converged && sr.marginal_error.to_double() <= 1e-28,
              "iters=" + std::to_string(sr.iterations) + ", cost=" + fmt_sci(sr.cost.to_double()), ""});
    }

    {
        auto t0 = Clock::now();
        const std::vector<double> a = {0.2, 0.5, 0.3};
        const std::vector<double> C = {0.0, 1.0, 4.0, 1.0, 0.0, 1.0, 4.0, 1.0, 0.0};
        const double div = mtb::math::mod12::sinkhorn_divergence(a, a, C, C, C, 0.15, 1e-13, 2000);
        push({"M12-SINKHORN-DIV-ZERO", 12, "Debiased Sinkhorn divergence S(a,a)=0", "binary64",
              "symmetry identity", std::abs(div), 1e-13, elapsed_us(t0),
              std::abs(div) <= 1e-13, "S_eps(a,a)=" + fmt_sci(div), ""});
    }

    {
        auto t0 = Clock::now();
        const std::vector<dd> x = {dd(0.0), dd(1.0), dd(3.0)};
        const std::vector<dd> a = {dd(1.0) / dd(4.0), dd(1.0) / dd(2.0), dd(1.0) / dd(4.0)};
        const std::vector<dd> y = {dd(1.0), dd(2.0), dd(4.0)};
        const std::vector<dd> b = {dd(1.0) / dd(2.0), dd(1.0) / dd(4.0), dd(1.0) / dd(4.0)};
        const dd w2 = mtb::math::mod12::wasserstein_1d_exact(x, a, y, b, 2);
        // Exact analytical W2^2 = 1/4*1^2 + 1/4*0^2 + 1/4*1^2 + 1/4*1^2 = 3/4 -> W2 = sqrt(3)/2
        const dd ref = ScalarTraits<dd>::sqrt(dd(3.0)) * dd(0.5);
        const double err = ScalarTraits<dd>::abs(w2 - ref).to_double();
        push({"M12-WASSERSTEIN-1D-DD", 12, "Exact 1D quantile Wasserstein-2 (dd)", "double-double",
              "analytical sqrt(3)/2", err, 1e-30, elapsed_us(t0), err <= 1e-30,
              "Matches sqrt(3)/2 to " + fmt_sci(err), dd_pair_json(w2)});
    }

    {
        auto t0 = Clock::now();
        const dd w2 = mtb::math::mod12::bures_wasserstein_2d_gaussian<dd>(
            dd(0.0), dd(0.0), dd(4.0), dd(0.0), dd(9.0),
            dd(3.0), dd(4.0), dd(1.0), dd(0.0), dd(4.0));
        // Exact: dx^2+dy^2 = 9+16=25; (2-1)^2 + (3-2)^2 = 2 -> W2 = sqrt(27) = 3*sqrt(3)
        const dd ref = dd(3.0) * ScalarTraits<dd>::sqrt(dd(3.0));
        const double err = ScalarTraits<dd>::abs(w2 - ref).to_double();
        push({"M12-BURES-W2-DD", 12, "2D Gaussian Bures-Wasserstein W2 (dd)", "double-double",
              "diagonal SPD exact 3*sqrt(3)", err, 1e-30, elapsed_us(t0), err <= 1e-30,
              "Matches 3*sqrt(3) to " + fmt_sci(err), dd_pair_json(w2)});
    }

    // -------------------------------------------------------------------------
    // MODULE 13: Bayesian Inference
    // -------------------------------------------------------------------------
    {
        auto t0 = Clock::now();
        const dd mu0(0.0), var0(4.0), obs_var(1.0);
        const std::vector<dd> data = {dd(1.0), dd(2.0), dd(3.0), dd(4.0)};
        // prec0 = 1/4, prec_post = 1/4 + 4 = 17/4, var_post = 4/17, mean_post = 10 * 4/17 = 40/17
        auto post = mtb::math::mod13::conjugate_gaussian_1d(mu0, var0, obs_var, data);
        const dd ref_mean = dd(40.0) / dd(17.0);
        const dd ref_var = dd(4.0) / dd(17.0);
        const double err = std::max(
            ScalarTraits<dd>::abs(post.mean - ref_mean).to_double(),
            ScalarTraits<dd>::abs(post.variance - ref_var).to_double());
        push({"M13-CONJUGATE-GAUSS-DD", 13, "Conjugate Gaussian posterior (dd)", "double-double",
              "exact 40/17, 4/17", err, 1e-30, elapsed_us(t0), err <= 1e-30,
              "Exact closed-form posterior", dd_pair_json(post.mean)});
    }

    {
        auto t0 = Clock::now();
        // Correlated 2D Gaussian: Sigma^-1 = [[2, -1], [-1, 2]], mean = [1.0, -0.5]
        auto U = [](const std::vector<double>& q) {
            const double d0 = q[0] - 1.0, d1 = q[1] + 0.5;
            return 0.5 * (2.0 * d0 * d0 - 2.0 * d0 * d1 + 2.0 * d1 * d1);
        };
        auto grad_U = [](const std::vector<double>& q, std::vector<double>& g) {
            const double d0 = q[0] - 1.0, d1 = q[1] + 0.5;
            g[0] = 2.0 * d0 - d1;
            g[1] = -d0 + 2.0 * d1;
        };
        mtb::math::mod13::HmcConfig c1{0.2, 12, 400, 1500, 0xA11CEULL};
        mtb::math::mod13::HmcConfig c2{0.2, 12, 400, 1500, 0xB0B13ULL};
        auto r1 = mtb::math::mod13::run_hmc({-2.0, 2.0}, U, grad_U, c1);
        auto r2 = mtb::math::mod13::run_hmc({3.0, -3.0}, U, grad_U, c2);
        std::vector<double> x1, x2;
        double mean0 = 0.0;
        for (const auto& s : r1.chain) { x1.push_back(s[0]); mean0 += s[0]; }
        for (const auto& s : r2.chain) { x2.push_back(s[0]); mean0 += s[0]; }
        mean0 /= static_cast<double>(x1.size() + x2.size());
        const double rhat = mtb::math::mod13::split_rhat({x1, x2});
        const double ess = mtb::math::mod13::estimate_ess(x1);
        const double err = std::abs(mean0 - 1.0);
        push({"M13-HMC-POSTERIOR", 13, "Hamiltonian Monte Carlo (2D Gauss)", "binary64",
              "correlated rho=0.5", err, 0.12, elapsed_us(t0),
              rhat < 1.05 && err <= 0.12 && r1.accept_rate >= 0.5 && ess > 200.0,
              "Rhat=" + fmt_sci(rhat) + ", ESS=" + fmt_sci(ess) + ", acc=" + fmt_sci(r1.accept_rate), ""});
    }

    // -------------------------------------------------------------------------
    // MODULE 14: Tensor Decomposition & Compression
    // -------------------------------------------------------------------------
    {
        auto t0 = Clock::now();
        mtb::math::mod14::Matrix<dd> A(4, 3);
        A(0, 0) = dd(3.0); A(0, 1) = dd(1.0); A(0, 2) = dd(1.0);
        A(1, 0) = dd(-1.0); A(1, 1) = dd(3.0); A(1, 2) = dd(2.0);
        A(2, 0) = dd(2.0); A(2, 1) = dd(-1.0); A(2, 2) = dd(4.0);
        A(3, 0) = dd(1.0); A(3, 1) = dd(2.0); A(3, 2) = dd(-2.0);
        auto svd = mtb::math::mod14::jacobi_svd(A);
        double max_err = 0.0;
        for (std::size_t i = 0; i < 4; ++i)
            for (std::size_t j = 0; j < 3; ++j) {
                dd rec(0.0);
                for (std::size_t k = 0; k < 3; ++k) rec = rec + svd.U(i, k) * svd.sigma[k] * svd.V(j, k);
                max_err = std::max(max_err, ScalarTraits<dd>::abs(rec - A(i, j)).to_double());
            }
        push({"M14-JACOBI-SVD-DD", 14, "One-sided cyclic Jacobi SVD (dd)", "double-double",
              "4x3 full rank", max_err, 1e-29, elapsed_us(t0), max_err <= 1e-29,
              "Reconstruction err=" + fmt_sci(max_err), dd_pair_json(svd.sigma[0])});
    }

    {
        auto t0 = Clock::now();
        mtb::math::mod14::Tensor3<double> X(4, 4, 4);
        for (std::size_t i = 0; i < 4; ++i)
            for (std::size_t j = 0; j < 4; ++j)
                for (std::size_t k = 0; k < 4; ++k) {
                    X(i, j, k) = std::sin((i + 1) * 0.5) * std::cos((j + 1) * 0.4) * std::exp(-0.2 * k) +
                                 0.3 * std::cos((i + 1) * 0.9) * std::sin((j + 1) * 0.7) * (k + 1) +
                                 0.01 * static_cast<double>((i * 3 + j * 5 + k * 7) % 11);
                }
        auto tk = mtb::math::mod14::hosvd_tucker(X, 2, 2, 2);
        auto rec = mtb::math::mod14::tucker_reconstruct(tk);
        double err2 = 0.0;
        for (std::size_t i = 0; i < X.data.size(); ++i) {
            const double d = X.data[i] - rec.data[i];
            err2 += d * d;
        }
        const bool bound_ok = err2 <= tk.truncated_bound_sq + 1e-12;
        push({"M14-HOSVD-TUCKER", 14, "Order-3 HOSVD / Tucker error bound", "binary64",
              "4x4x4 -> core 2x2x2", std::sqrt(err2), std::sqrt(tk.truncated_bound_sq) + 1e-12,
              elapsed_us(t0), bound_ok,
              "||X-Xhat||_F=" + fmt_sci(std::sqrt(err2)) + " <= bound " + fmt_sci(std::sqrt(tk.truncated_bound_sq)), ""});
    }

    {
        auto t0 = Clock::now();
        mtb::math::mod14::Tensor3<double> X(4, 4, 4, 0.0);
        const std::array<double, 4> a0{1, 0.5, -0.3, 0.8}, b0{0.2, 1, 0.4, -0.6}, c0{0.7, -0.2, 0.9, 0.3};
        const std::array<double, 4> a1{-0.4, 0.9, 0.2, 0.6}, b1{1, -0.3, 0.5, 0.1}, c1{0.3, 0.8, -0.5, 0.4};
        for (std::size_t i = 0; i < 4; ++i)
            for (std::size_t j = 0; j < 4; ++j)
                for (std::size_t k = 0; k < 4; ++k)
                    X(i, j, k) = 2.0 * a0[i] * b0[j] * c0[k] + 1.5 * a1[i] * b1[j] * c1[k];
        auto cp = mtb::math::mod14::cp_als_3d(X, 2, 200, 1e-10);
        push({"M14-CP-ALS-3D", 14, "Rank-2 CP-ALS tensor recovery", "binary64",
              "exact rank-2 4x4x4", cp.rel_error, 1e-8, elapsed_us(t0), cp.rel_error <= 1e-8,
              "iters=" + std::to_string(cp.iterations) + ", rel_err=" + fmt_sci(cp.rel_error), ""});
    }

    {
        auto t0 = Clock::now();
        mtb::math::mod14::Tensor3<double> X(6, 6, 6, 0.0);
        for (std::size_t i = 0; i < 6; ++i)
            for (std::size_t j = 0; j < 6; ++j)
                for (std::size_t k = 0; k < 6; ++k)
                    X(i, j, k) = std::sin(0.5 * (i + 1)) * std::cos(0.4 * (j + 1)) * std::sin(0.3 * (k + 1)) +
                                 0.5 * std::cos(0.7 * (i + 1)) * std::sin(0.6 * (j + 1)) * std::cos(0.5 * (k + 1));
        auto tt = mtb::math::mod14::tt_svd_3d(X, 1e-10);
        auto rec = mtb::math::mod14::tt_reconstruct_3d(tt);
        double err2 = 0.0;
        for (std::size_t i = 0; i < X.data.size(); ++i) {
            const double d = X.data[i] - rec.data[i];
            err2 += d * d;
        }
        const double rel = std::sqrt(err2) / X.frob_norm();
        push({"M14-TT-SVD-3D", 14, "Tensor Train TT-SVD compression", "binary64",
              "6x6x6 low-rank", rel, 1e-9, elapsed_us(t0),
              rel <= 1e-9 && tt.compression_ratio > 1.5,
              "ranks=(" + std::to_string(tt.r1) + "," + std::to_string(tt.r2) + "), ratio=" + fmt_sci(tt.compression_ratio) + "x", ""});
    }

    // -------------------------------------------------------------------------
    // MODULE 15: Spectral & Wavelet Mathematics
    // -------------------------------------------------------------------------
    {
        auto t0 = Clock::now();
        const std::size_t N = 16;
        std::vector<mtb::math::mod15::Complex<dd>> x(N), x_fft(N);
        dd energy_t(0.0);
        for (std::size_t i = 0; i < N; ++i) {
            const dd v = ScalarTraits<dd>::sin(dd(static_cast<double>(i)) * dd(7.0) / dd(10.0)) +
                         dd(3.0) / dd(10.0) * ScalarTraits<dd>::cos(dd(static_cast<double>(i)) * dd(11.0) / dd(10.0));
            x[i] = {v, dd(0.0)};
            x_fft[i] = x[i];
            energy_t = energy_t + v * v;
        }
        auto ref_dft = mtb::math::mod15::dft_direct(x);
        mtb::math::mod15::fft_radix2(x_fft, false);
        dd energy_f(0.0);
        double max_dft_err = 0.0;
        for (std::size_t k = 0; k < N; ++k) {
            energy_f = energy_f + (x_fft[k].re * x_fft[k].re + x_fft[k].im * x_fft[k].im);
            max_dft_err = std::max(max_dft_err, ScalarTraits<dd>::abs(x_fft[k].re - ref_dft[k].re).to_double());
            max_dft_err = std::max(max_dft_err, ScalarTraits<dd>::abs(x_fft[k].im - ref_dft[k].im).to_double());
        }
        const double parseval_err = ScalarTraits<dd>::abs(energy_f / dd(static_cast<double>(N)) - energy_t).to_double();
        mtb::math::mod15::fft_radix2(x_fft, true);
        double rt_err = 0.0;
        for (std::size_t i = 0; i < N; ++i) {
            rt_err = std::max(rt_err, ScalarTraits<dd>::abs(x_fft[i].re - x[i].re).to_double());
        }
        const double err = std::max({max_dft_err, parseval_err, rt_err});
        push({"M15-FFT-PARSEVAL-DD", 15, "Radix-2 FFT vs DFT & Parseval (dd)", "double-double",
              "N=16 native dd twiddles", err, 1e-29, elapsed_us(t0), err <= 1e-29,
              "Parseval=" + fmt_sci(parseval_err) + ", RT=" + fmt_sci(rt_err), dd_pair_json(energy_t)});
    }

    {
        auto t0 = Clock::now();
        std::vector<dd> sig(16);
        for (std::size_t i = 0; i < 16; ++i) {
            sig[i] = ScalarTraits<dd>::sin(dd(static_cast<double>(i)) * dd(2.0) / dd(5.0)) + dd(static_cast<double>(i)) / dd(10.0);
        }
        auto hw = mtb::math::mod15::dwt_haar_forward(sig);
        auto hrec = mtb::math::mod15::dwt_haar_inverse(hw);
        auto dw = mtb::math::mod15::dwt_db4_forward(sig);
        auto drec = mtb::math::mod15::dwt_db4_inverse(dw);
        double err = 0.0;
        for (std::size_t i = 0; i < 16; ++i) {
            err = std::max(err, ScalarTraits<dd>::abs(hrec[i] - sig[i]).to_double());
            err = std::max(err, ScalarTraits<dd>::abs(drec[i] - sig[i]).to_double());
        }
        push({"M15-DB4-HAAR-DD", 15, "Haar & Daubechies-4 DWT/IDWT (dd)", "double-double",
              "orthogonal exact radicals", err, 1e-29, elapsed_us(t0), err <= 1e-29,
              "Max round-trip err=" + fmt_sci(err), ""});
    }

    {
        auto t0 = Clock::now();
        const std::size_t N = 16;
        std::vector<double> nodes, D;
        mtb::math::mod15::chebyshev_diff_matrix(N, nodes, D);
        std::vector<double> f(N + 1);
        for (std::size_t i = 0; i <= N; ++i) f[i] = std::exp(nodes[i]);
        double max_err = 0.0;
        for (std::size_t i = 0; i <= N; ++i) {
            double df = 0.0;
            for (std::size_t j = 0; j <= N; ++j) df += D[i * (N + 1) + j] * f[j];
            max_err = std::max(max_err, std::abs(df - f[i]));
        }
        push({"M15-CHEB-DIFF-SPEC", 15, "Chebyshev spectral diff of exp(x)", "binary64",
              "N=16 CGL nodes", max_err, 1e-12, elapsed_us(t0), max_err <= 1e-12,
              "Exponential accuracy err=" + fmt_sci(max_err), ""});
    }

    // -------------------------------------------------------------------------
    // MODULE 16: Advanced Stochastic Simulation
    // -------------------------------------------------------------------------
    {
        auto t0 = Clock::now();
        const std::array<double, 7> ps = {1e-6, 1e-3, 0.05, 0.5, 0.95, 0.999, 1.0 - 1e-6};
        double max_err = 0.0;
        for (double p : ps) {
            const double x = mtb::math::mod16::norm_inv_cdf(p);
            const double p_back = 0.5 * std::erfc(-x * 0.70710678118654752440);
            max_err = std::max(max_err, std::abs(p_back - p));
        }
        push({"M16-INV-NORM-HALLEY", 16, "Acklam + Halley inverse normal CDF", "binary64",
              "p in [1e-6, 1-1e-6]", max_err, 1e-14, elapsed_us(t0), max_err <= 1e-14,
              "Max round-trip err=" + fmt_sci(max_err), ""});
    }

    {
        auto t0 = Clock::now();
        auto sr = mtb::math::mod16::compare_em_vs_milstein_gbm(1.0, 0.05, 0.6, 1.0, 128, 2000, 0x16C0DEULL);
        push({"M16-SDE-MILSTEIN", 16, "GBM SDE strong error: Milstein vs EM", "binary64",
              "sigma=0.6, 128 steps", sr.milstein_strong_err, sr.euler_strong_err, elapsed_us(t0),
              sr.ratio > 1.5,
              "EM=" + fmt_sci(sr.euler_strong_err) + ", Milstein=" + fmt_sci(sr.milstein_strong_err) +
              " (" + fmt_sci(sr.ratio) + "x better)", ""});
    }

    {
        auto t0 = Clock::now();
        auto vr = mtb::math::mod16::compare_variance_reduction(4000, 0x51A7E16ULL);
        const double err = std::abs(vr.control_est - vr.exact_val);
        push({"M16-VAR-REDUCTION", 16, "Control variate variance reduction", "binary64",
              "int_0^1 exp(x) dx", err, 5e-3, elapsed_us(t0),
              vr.reduction_factor > 20.0 && err <= 5e-3,
              "var_reduction=" + fmt_sci(vr.reduction_factor) + "x", ""});
    }

    // -------------------------------------------------------------------------
    // MODULE 17: Numerical Stability & Condition Estimation
    // -------------------------------------------------------------------------
    {
        auto t0 = Clock::now();
        const auto H6 = mtb::math::mod17::hilbert_matrix<double>(6);
        const double k1 = mtb::math::mod17::estimate_cond1(H6, 6);
        // Exact 1-norm condition number of Hilbert(6) is 29070279.0
        const double ref = 29070279.0;
        const double rel_err = std::abs(k1 - ref) / ref;
        push({"M17-HILBERT-COND1", 17, "Higham/Hager 1-norm cond(Hilbert 6)", "binary64",
              "kappa_1 = 2.907e7", rel_err, 0.05, elapsed_us(t0), rel_err <= 0.05,
              "est=" + fmt_sci(k1) + ", exact=" + fmt_sci(ref), ""});
    }

    {
        auto t0 = Clock::now();
        const std::size_t n = 8;
        const auto H = mtb::math::mod17::hilbert_matrix<double>(n);
        std::vector<std::vector<double>> cols(n, std::vector<double>(n));
        for (std::size_t j = 0; j < n; ++j)
            for (std::size_t i = 0; i < n; ++i)
                cols[j][i] = H[i * n + j];
        const double def_cgs = mtb::math::mod17::orthogonality_defect(mtb::math::mod17::gram_schmidt(cols, 0));
        const double def_mgs2 = mtb::math::mod17::orthogonality_defect(mtb::math::mod17::gram_schmidt(cols, 2));
        std::vector<std::vector<double>> Qh;
        std::vector<double> Rh;
        mtb::math::mod17::householder_qr(cols, Qh, Rh);
        const double def_hh = mtb::math::mod17::orthogonality_defect(Qh);
        // Householder QR in dd
        const auto Hdd = mtb::math::mod17::hilbert_matrix<dd>(n);
        std::vector<std::vector<dd>> cols_dd(n, std::vector<dd>(n));
        for (std::size_t j = 0; j < n; ++j)
            for (std::size_t i = 0; i < n; ++i)
                cols_dd[j][i] = Hdd[i * n + j];
        std::vector<std::vector<dd>> Qh_dd;
        std::vector<dd> Rh_dd;
        mtb::math::mod17::householder_qr(cols_dd, Qh_dd, Rh_dd);
        const double def_hh_dd = mtb::math::mod17::orthogonality_defect(Qh_dd).to_double();
        push({"M17-GS-MGS2-QR", 17, "Hilbert(8) CGS vs MGS2 vs Householder QR", "binary64 / dd",
              "kappa_1 ~ 3.4e10", def_hh_dd, 1e-29, elapsed_us(t0),
              def_mgs2 <= 1e-14 && def_hh <= 1e-14 && def_hh_dd <= 1e-29 && def_cgs > 1e-4,
              "CGS=" + fmt_sci(def_cgs) + ", MGS2=" + fmt_sci(def_mgs2) + ", HH64=" + fmt_sci(def_hh) + ", HHdd=" + fmt_sci(def_hh_dd), ""});
    }

    // -------------------------------------------------------------------------
    // MODULE 18: Adaptive Precision Computation
    // -------------------------------------------------------------------------
    {
        auto t0 = Clock::now();
        const std::vector<double> vals = {1e16, 3.5, -1e16};
        auto res = mtb::math::mod18::adaptive_precision_sum(vals, 1e-14);
        const double err = std::abs(res.value.to_double() - 3.5);
        push({"M18-ADAPTIVE-SUM", 18, "Adaptive precision cancellation escalation", "exact expansion",
              "kappa ~ 5.7e15", err, 1e-15, elapsed_us(t0),
              (err == 0.0 && res.selected_tier == mtb::math::mod18::PrecisionTier::DoubleDouble106) ||
              (err == 0.0 && res.selected_tier == mtb::math::mod18::PrecisionTier::ExactExpansion),
              "tier_bits=" + std::to_string(static_cast<int>(res.selected_tier)) + ", cond=" + fmt_sci(res.condition_number), ""});
    }

    {
        auto t0 = Clock::now();
        const std::size_t n = 10;
        const auto H = mtb::math::mod17::hilbert_matrix<dd>(n);
        std::vector<dd> x_true(n, dd(1.0)), b(n, dd(0.0));
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = 0; j < n; ++j)
                b[i] = b[i] + H[i * n + j] * x_true[j];
        auto rf = mtb::math::mod18::mixed_precision_iterative_refinement(H, b, n, 1e-15, 25);
        push({"M18-MIXED-REFINEMENT", 18, "Carson-Higham mixed refinement Hilbert(10)", "binary64 LU + dd res",
              "kappa_1 ~ 3.5e13", rf.final_rel_residual, 1e-14, elapsed_us(t0),
              rf.converged && rf.final_rel_residual <= 1e-14,
              "iters=" + std::to_string(rf.iterations) + ", rel_res=" + fmt_sci(rf.final_rel_residual), ""});
    }

    // -------------------------------------------------------------------------
    // MODULE 19: Physically Based Simulation Mathematics
    // -------------------------------------------------------------------------
    {
        auto t0 = Clock::now();
        using D = mtb::math::mod09::Dual<dd>;
        const dd mu = dd(5.0) / dd(2.0);
        const dd lam = dd(7.0) / dd(3.0);
        const std::array<dd, 4> F = {dd(11.0) / dd(10.0), dd(1.0) / dd(5.0), dd(-1.0) / dd(10.0), dd(13.0) / dd(10.0)};
        const auto P = mtb::math::mod19::neo_hookean_2d_pk1(F, mu, lam);
        double max_err = 0.0;
        for (std::size_t idx = 0; idx < 4; ++idx) {
            std::array<D, 4> Fd = {D(F[0], dd(0.0)), D(F[1], dd(0.0)), D(F[2], dd(0.0)), D(F[3], dd(0.0))};
            Fd[idx].dot = dd(1.0);
            const D e = mtb::math::mod19::neo_hookean_2d_energy(Fd, D(mu, dd(0.0)), D(lam, dd(0.0)));
            max_err = std::max(max_err, ScalarTraits<dd>::abs(P[idx] - e.dot).to_double());
        }
        push({"M19-NEOHOOKEAN-AD-DD", 19, "2D Neo-Hookean PK1 vs Dual<dd> AD", "double-double",
              "exact continuum stress", max_err, 1e-29, elapsed_us(t0), max_err <= 1e-29,
              "Max |P_analytic - dPsi/dF_AD|=" + fmt_sci(max_err), dd_pair_json(P[0])});
    }

    {
        auto t0 = Clock::now();
        mtb::math::mod19::XpbdParticle p0{{0.0, 0.0, 0.0}, 1.0};
        mtb::math::mod19::XpbdParticle p1{{1.5, 0.0, 0.0}, 1.0};
        double lam = 0.0;
        const double c_res = mtb::math::mod19::xpbd_solve_distance(p0, p1, 1.0, 0.0, 1.0 / 120.0, lam);
        // Verify Poly6 & Spiky 3D normalization integrals int_0^h 4*pi*r^2*W(r,h) dr == 1 via Simpson (n=512)
        const double h = 0.8;
        const int ns = 512;
        double sum_p6 = 0.0, sum_sp = 0.0;
        const double dr = h / ns;
        for (int i = 0; i <= ns; ++i) {
            const double r = i * dr;
            const double w = (i == 0 || i == ns) ? 1.0 : (i % 2 == 1 ? 4.0 : 2.0);
            const double shell = w * 4.0 * ScalarTraits<double>::pi() * r * r;
            sum_p6 += shell * mtb::math::mod19::sph_poly6_3d(r, h);
            sum_sp += shell * mtb::math::mod19::sph_spiky_3d(r, h);
        }
        const double p6_err = std::abs(sum_p6 * dr / 3.0 - 1.0);
        const double sp_err = std::abs(sum_sp * dr / 3.0 - 1.0);
        const double sph_err = std::max(p6_err, sp_err);
        const double err = std::max(c_res, sph_err);
        push({"M19-XPBD-SPH", 19, "XPBD constraint + SPH Poly6/Spiky norm", "binary64",
              "alpha=0, 3D radial int", err, 1e-10, elapsed_us(t0), err <= 1e-10,
              "XPBD_C=" + fmt_sci(c_res) + ", Poly6=" + fmt_sci(p6_err) + ", Spiky=" + fmt_sci(sp_err), ""});
    }

    // -------------------------------------------------------------------------
    // MODULE 20: AI Mathematical Reasoning & Certified Verification
    // -------------------------------------------------------------------------
    {
        auto t0 = Clock::now();
        using EN = mtb::math::mod20::ExprNode;
        using OK = mtb::math::mod20::OpKind;
        auto x = EN::var();
        auto s = EN::unary(OK::Sin, x);
        auto c = EN::unary(OK::Cos, x);
        // True identity: sin(x)^2 + cos(x)^2 == 1
        auto lhs_true = EN::binary(OK::Add, EN::binary(OK::Mul, s, s), EN::binary(OK::Mul, c, c));
        auto rhs_true = EN::constant(1.0);
        auto cert_true = mtb::math::mod20::certify_identity(lhs_true, rhs_true, -1.5, 1.5, 24, 1e-12);

        // False (hallucinated) identity: sin(2x) == 2*sin(x)
        auto lhs_false = EN::unary(OK::Sin, EN::binary(OK::Mul, EN::constant(2.0), x));
        auto rhs_false = EN::binary(OK::Mul, EN::constant(2.0), s);
        auto cert_false = mtb::math::mod20::certify_identity(lhs_false, rhs_false, -1.5, 1.5, 24, 1e-12);

        push({"M20-CERTIFY-IDENTITY", 20, "Interval+Dual AI identity prover/refuter", "interval + dual",
              "true vs hallucinated trig", cert_true.max_deriv_residual, 1e-12, elapsed_us(t0),
              cert_true.verified && cert_false.counterexample_found,
              "true_ok=" + std::string(cert_true.verified ? "1" : "0") +
              ", refuted_false=" + std::string(cert_false.counterexample_found ? "1" : "0"), ""});
    }

    {
        auto t0 = Clock::now();
        mtb::math::mod20::KnowledgeLedger ledger;
        const bool i1 = ledger.try_insert("K1", "Sinkhorn", "f_i = -eps * logsumexp(log b + (g - C)/eps)");
        const bool i2 = ledger.try_insert("K2", "sinkhorn", "f_i=-eps*logsumexp(log b+(g-C)/eps)"); // duplicate
        const bool i3 = ledger.try_insert("K3", "XPBD", "dlambda = -(C + a*lam)/(w + a)");
        push({"M20-KNOWLEDGE-LEDGER", 20, "FNV-1a append-only KnowledgeLedger", "integer hash",
              "dedup + no auto-delete", (ledger.size() == 2 && ledger.duplicates_rejected() == 1) ? 0.0 : 1.0,
              0.0, elapsed_us(t0), i1 && !i2 && i3 && ledger.size() == 2 && ledger.duplicates_rejected() == 1,
              "stored=2, duplicates_rejected=1", ""});
    }

    // Emit structured JSON
    int passed = 0;
    for (const auto& r : results) if (r.passed) ++passed;

    std::cout << "{\n";
    std::cout << "  \"suite\": \"MTBStudioX Pro HM AML V10 — Modules 11-20\",\n";
    std::cout << "  \"projectFormatVersion\": 9,\n";
    std::cout << "  \"compiler\": \"" << MTB_TEST_COMPILER << "\",\n";
    std::cout << "  \"environment\": \"" << MTB_TEST_PLATFORM << "\",\n";
    std::cout << "  \"totalTests\": " << results.size() << ",\n";
    std::cout << "  \"passedTests\": " << passed << ",\n";
    std::cout << "  \"results\": [\n";
    for (std::size_t i = 0; i < results.size(); ++i) {
        const auto& r = results[i];
        std::cout << "    {\n";
        std::cout << "      \"id\": \"" << r.id << "\",\n";
        std::cout << "      \"module\": " << r.module << ",\n";
        std::cout << "      \"name\": \"" << json_escape(r.name) << "\",\n";
        std::cout << "      \"precisionMode\": \"" << r.precisionMode << "\",\n";
        std::cout << "      \"conditioning\": \"" << json_escape(r.conditioning) << "\",\n";
        std::cout << "      \"errorStr\": \"" << fmt_sci(r.error) << "\",\n";
        std::cout << "      \"targetStr\": \"" << fmt_sci(r.target) << "\",\n";
        std::cout << "      \"latencyUs\": " << std::fixed << std::setprecision(2) << r.latencyUs << ",\n";
        std::cout << "      \"passed\": " << (r.passed ? "true" : "false") << ",\n";
        std::cout << "      \"notes\": \"" << json_escape(r.notes) << "\"";
        if (!r.ddPairJson.empty()) {
            std::cout << ",\n      \"ddPair\": " << r.ddPairJson;
        }
        std::cout << "\n    }" << (i + 1 < results.size() ? "," : "") << "\n";
    }
    std::cout << "  ]\n";
    std::cout << "}\n";

    return (passed == static_cast<int>(results.size())) ? 0 : 1;
}
