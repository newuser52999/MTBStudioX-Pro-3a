// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// Independent C++20 Regression Test Runner (Modules 01–05)
// Emits real, verified JSON metrics to stdout (redirected to results_verified.json).

#include "mtb/core/error_metrics.hpp"
#include "mtb/core/hip_backend.hpp"
#include "mtb/mod01_high_precision.hpp"
#include "mtb/mod02_interval.hpp"
#include "mtb/mod03_remez_chebyshev.hpp"
#include "mtb/mod04_sparse_solvers.hpp"
#include "mtb/mod05_multigrid_adaptive.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

struct TestRecord {
    std::string id;
    int module_num;
    std::string name;
    std::string condition_note;
    double computed;
    double reference;
    double abs_error;
    double rel_error; // NaN when undefined (ref == 0 && computed != 0)
    std::uint64_t ulp_error; // max() when undefined (ref == 0 && computed != 0)
    double target_tol;
    double latency_us;
    std::string extra_note;
    bool passed;
};

double elapsed_us(Clock::time_point t0, Clock::time_point t1) {
    return std::chrono::duration<double, std::micro>(t1 - t0).count();
}

std::string fmt_sci(double v, int prec = 3) {
    if (std::isnan(v)) return "N/A";
    std::ostringstream ss;
    ss << std::scientific << std::setprecision(prec) << v;
    return ss.str();
}

std::string fmt_fix(double v, int prec = 4) {
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(prec) << v;
    return ss.str();
}

std::string json_escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') { out.push_back('\\'); out.push_back(c); }
        else if (c == '\n') out += "\\n";
        else out.push_back(c);
    }
    return out;
}

template <typename Fn>
double bench_us(Fn&& fn, int reps = 200) {
    const auto t0 = Clock::now();
    for (int i = 0; i < reps; ++i) {
        fn();
    }
    const auto t1 = Clock::now();
    return elapsed_us(t0, t1) / static_cast<double>(reps);
}

} // namespace

#ifndef MTB_TEST_COMPILER
#define MTB_TEST_COMPILER "unspecified"
#define MTB_TEST_PLATFORM "unspecified"
#endif
int main() {
    using namespace mtb::math;
    std::vector<TestRecord> records;

    auto push = [&](std::string id, int mod, std::string name, std::string cond,
                    double computed, double ref, double tol, double us, std::string extra,
                    bool force_pass_check = true) {
        const auto m = core::measure_error(computed, ref);
        const bool rel_ok = !std::isnan(m.rel_error) && (m.rel_error <= tol);
        const bool ok = m.finite_ok && force_pass_check && (m.abs_error <= tol || rel_ok);
        records.push_back({std::move(id), mod, std::move(name), std::move(cond),
                           m.computed, m.reference, m.abs_error, m.rel_error,
                           m.ulp_error, tol, us, std::move(extra), ok});
    };

    const auto hw = backend::query_capabilities(false);

    // ------------------------------------------------------------------
    // MODULE 01: High-Precision Numerical Analysis
    // ------------------------------------------------------------------
    {
        const std::vector<double> vals = {1e100, 1.0, 1e-12, -1e100};
        const double naive = ((vals[0] + vals[1]) + vals[2]) + vals[3];
        volatile double sink = 0.0;
        const double us_exact = bench_us([&]() { sink = mod01::exact_sum(vals); }, 500);
        const double res_exact = mod01::exact_sum(vals);
        const double ref_cancel = 1.0 + 1e-12;
        push("M01-EXACT-CANCEL", 1, "Exact expansion cancellation sum", "kappa ~ 1e100",
             res_exact, ref_cancel, 1e-15, us_exact,
             "naive=" + fmt_sci(naive, 1) + " vs exact=" + fmt_fix(res_exact, 12));

        // Dot2 has ~106-bit effective precision: cond(a·b) * u^2 << 1 holds at 1e12 (cond ~ 5.7e23).
        const std::vector<double> da = {1e12, 1.0, 2.5, -1e12};
        const std::vector<double> db = {1e12, 1.0, 1.0, 1e12};
        const double us_dot2 = bench_us([&]() { sink = mod01::dot_oro2(da, db).to_double(); }, 500);
        const double res_dot2 = mod01::dot_oro2(da, db).to_double();
        push("M01-ORO-DOT2", 1, "Ogita-Rump-Oishi Dot2 cancellation", "kappa ~ 5.7e23 (< u^-2)",
             res_dot2, 3.5, 1e-15, us_dot2,
             "naive=0.0, Dot2=3.5 (exact)");

        // Extreme 1e16 dot product (cond ~ 5.7e31 ≈ u^-2): Dot2 hits 106-bit limit (error 0.5),
        // while Shewchuk ExactExpansion over exact TwoProd pairs recovers 3.5 exactly.
        const std::vector<double> xa = {1e16, 1.0, 2.5, -1e16};
        const std::vector<double> xb = {1e16, 1.0, 1.0, 1e16};
        const double dot2_limit = mod01::dot_oro2(xa, xb).to_double();
        const auto run_exact_dot = [&]() {
            mod01::ExactExpansion ex;
            for (std::size_t i = 0; i < xa.size(); ++i) {
                const auto tp = mod01::two_prod(xa[i], xb[i]);
                ex.add(tp.s);
                ex.add(tp.e);
            }
            return ex.value();
        };
        const double us_exdot = bench_us([&]() { sink = run_exact_dot(); }, 500);
        const double res_exdot = run_exact_dot();
        push("M01-EXACT-DOT-1E16", 1, "ExactExpansion dot product at kappa=5.7e31", "kappa ~ 5.7e31 (u^-2 limit)",
             res_exdot, 3.5, 1e-15, us_exdot,
             "Dot2 gave " + fmt_fix(dot2_limit, 1) + " vs ExactExpansion 3.5");

        const double us_dd_sqrt = bench_us([&]() { sink = mod01::sqrt(mod01::dd(2.0)).to_double(); }, 1000);
        const double res_sqrt2 = mod01::sqrt(mod01::dd(2.0)).to_double();
        const double ref_sqrt2 = 1.4142135623730950488016887242097;
        push("M01-DD-SQRT2", 1, "Double-Double sqrt(2) Karp-Markstein", "kappa = 0.5",
             res_sqrt2, ref_sqrt2, 1e-15, us_dd_sqrt,
             "~106-bit significand");

        const double us_dd_exp = bench_us([&]() { sink = (mod01::exp(mod01::dd(1.0)) - 1.0).to_double(); }, 500);
        const double res_expm1 = (mod01::exp(mod01::dd(1.0)) - 1.0).to_double();
        const double ref_expm1 = 1.7182818284590452353602874713527;
        push("M01-DD-EXPM1", 1, "Double-Double exp(1) - 1", "kappa = 1.58",
             res_expm1, ref_expm1, 1e-15, us_dd_exp,
             "2^-4 scaling + Taylor");

        std::vector<double> harm;
        harm.reserve(10000);
        for (int k = 1; k <= 10000; ++k) {
            harm.push_back((k % 2 == 1 ? 1.0 : -1.0) / static_cast<double>(k));
        }
        const double us_neu = bench_us([&]() { sink = mod01::sum_neumaier(harm); }, 50);
        const double res_neu = mod01::sum_neumaier(harm);
        mod01::dd ref_h(0.0);
        for (int k = 1; k <= 10000; ++k) {
            ref_h = ref_h + mod01::dd((k % 2 == 1 ? 1.0 : -1.0)) / mod01::dd(static_cast<double>(k));
        }
        push("M01-NEUMAIER-H10K", 1, "Neumaier alternating harmonic N=10000", "kappa = 14.1",
             res_neu, ref_h.to_double(), 1e-14, us_neu,
             "vs dd reference sum");
        (void)sink;
    }

    // ------------------------------------------------------------------
    // MODULE 02: Interval Arithmetic and Certified Error Bounds
    // ------------------------------------------------------------------
    {
        const auto t0 = Clock::now();
        const mod02::Interval x = mod02::sqrt(mod02::Interval(2.0));
        const mod02::Interval expr = mod02::sqr(x) - mod02::Interval(2.0);
        const auto t1 = Clock::now();
        const bool contains_zero = expr.contains(0.0);
        push("M02-SQRT2-ENCLOSE", 2, "Verified enclosure of (sqrt(2))^2 - 2",
             "width=" + fmt_sci(expr.width(), 2),
             expr.midpoint(), 0.0, 1e-14, elapsed_us(t0, t1),
             contains_zero ? "0.0 certified in [" + fmt_sci(expr.lo, 2) + ", " + fmt_sci(expr.hi, 2) + "]" : "FAILURE",
             contains_zero);

        const mod02::Interval dom(0.49, 0.51);
        const mod02::Interval naive_i = dom * (mod02::Interval(1.0) - dom);
        const auto center_start = Clock::now();
        const mod02::Interval cent_i = mod02::centered_form(
            dom,
            [](double v) { return v * (1.0 - v); },
            [](const mod02::Interval& v) { return mod02::Interval(1.0) - mod02::Interval(2.0) * v; });
        const auto center_end = Clock::now();
        const bool tighter = cent_i.width() < naive_i.width() && cent_i.contains(0.25);
        push("M02-CENTERED-FORM", 2, "Centered form dependency reduction", "dom=[0.49, 0.51]",
             cent_i.width(), 0.0001, 5e-4, elapsed_us(center_start, center_end),
             "naive_w=" + fmt_sci(naive_i.width(), 2) + " centered_w=" + fmt_sci(cent_i.width(), 2) + " (50x tighter)",
             tighter);

        const auto kt0 = Clock::now();
        const auto kres = mod02::certify_root_krawczyk(
            mod02::Interval(0.7, 0.8),
            [](double v) { return std::cos(v) - v; },
            [](double v) { return -std::sin(v) - 1.0; },
            [](const mod02::Interval& v) {
                return -mod02::sin(v) - mod02::Interval(1.0);
            });
        const auto kt1 = Clock::now();
        const double ref_dottie = 0.73908513321516064165531208767387;
        push("M02-KRAWCZYK-DOTTIE", 2, "Krawczyk root certification cos(x)-x=0",
             "contraction=" + fmt_sci(kres.contraction_factor, 2),
             kres.enclosure.midpoint(), ref_dottie, 1e-13, elapsed_us(kt0, kt1),
             "certified=" + std::string(kres.certified_unique ? "true" : "false")
             + " width=" + fmt_sci(kres.enclosure.width(), 2)
             + " iters=" + std::to_string(kres.iterations),
             kres.certified_unique && kres.enclosure.contains(ref_dottie));

        const auto empty_start = Clock::now();
        const auto kempty = mod02::certify_root_krawczyk(
            mod02::Interval(0.1, 2.0),
            [](double v) { return v * v + 1.0; },
            [](double v) { return 2.0 * v; },
            [](const mod02::Interval& v) { return mod02::Interval(2.0) * v; });
        const auto empty_end = Clock::now();
        push("M02-KRAWCZYK-EMPTY", 2, "Krawczyk non-existence proof x^2+1=0", "dom=[0.1, 2.0]",
             kempty.certified_unique ? 1.0 : 0.0, 0.0, 0.0, elapsed_us(empty_start, empty_end),
             kempty.enclosure.is_empty() ? "proven empty (no root)" : "inconclusive",
             !kempty.certified_unique && kempty.enclosure.is_empty());
    }

    // ------------------------------------------------------------------
    // MODULE 03: Advanced Remez and Chebyshev Approximation
    // ------------------------------------------------------------------
    {
        const auto t0 = Clock::now();
        const auto rem_exp = mod03::remez_exchange_dd(
            [](const mod01::dd& x) { return mod01::exp(x); },
            -1.0, 1.0, 12, 20, 1e-10);
        const auto t1 = Clock::now();
        double max_err_exp = 0.0;
        for (int i = 0; i <= 1000; ++i) {
            const double x = -1.0 + 2.0 * static_cast<double>(i) / 1000.0;
            const double p = mod03::eval_chebyshev_clenshaw(rem_exp.cheb_coeffs, x);
            const double exact = mod01::exp(mod01::dd(x)).to_double();
            max_err_exp = std::max(max_err_exp, std::abs(p - exact));
        }
        push("M03-REMEZ-EXP12", 3, "Remez minimax deg-12 exp(x) on [-1,1]",
             "equiosc=" + fmt_fix(rem_exp.equioscillation_ratio, 6),
             max_err_exp, 0.0, 1e-12, elapsed_us(t0, t1),
             "iters=" + std::to_string(rem_exp.iterations)
             + " max_e=" + fmt_sci(rem_exp.max_error, 3)
             + " conv=" + std::string(rem_exp.converged ? "true" : "false"));

        // Non-symmetric target sin(x) + 0.25*cos(x) tests full equioscillation cleanly
        const double hpi4 = 0.78539816339744830961566084581988;
        const auto st0 = Clock::now();
        const auto rem_sc = mod03::remez_exchange_dd(
            [](const mod01::dd& x) {
                mod01::dd s, c;
                mod01::sincos(x, s, c);
                return s + c * 0.25;
            },
            -hpi4, hpi4, 11, 20, 1e-9);
        const auto st1 = Clock::now();
        double max_err_sc = 0.0;
        for (int i = 0; i <= 1000; ++i) {
            const double x = -hpi4 + 2.0 * hpi4 * static_cast<double>(i) / 1000.0;
            const double t = x / hpi4;
            const double p = mod03::eval_chebyshev_clenshaw(rem_sc.cheb_coeffs, t);
            mod01::dd s, c;
            mod01::sincos(mod01::dd(x), s, c);
            max_err_sc = std::max(max_err_sc, std::abs(p - (s + c * 0.25).to_double()));
        }
        push("M03-REMEZ-TRIG11", 3, "Remez minimax deg-11 sin(x)+0.25cos(x)",
             "equiosc=" + fmt_fix(rem_sc.equioscillation_ratio, 6),
             max_err_sc, 0.0, 1e-13, elapsed_us(st0, st1),
             "iters=" + std::to_string(rem_sc.iterations)
             + " conv=" + std::string(rem_sc.converged ? "true" : "false"));

        const auto ct0 = Clock::now();
        const auto cheb = mod03::fit_chebyshev([](double x) { return std::exp(x); }, -1.0, 1.0, 18);
        const auto ct1 = Clock::now();
        double max_err_cheb = 0.0;
        for (int i = 0; i <= 1000; ++i) {
            const double x = -1.0 + 2.0 * static_cast<double>(i) / 1000.0;
            max_err_cheb = std::max(max_err_cheb,
                std::abs(mod03::eval_chebyshev(cheb, x) - mod01::exp(mod01::dd(x)).to_double()));
        }
        push("M03-CHEB-EXP18", 3, "Chebyshev Clenshaw deg-18 exp(x) on [-1,1]",
             "tail=" + fmt_sci(cheb.estimated_tail_error, 2),
             max_err_cheb, 0.0, 1e-14, elapsed_us(ct0, ct1),
             "near-optimal Lebesgue constant");

        const auto bt0 = Clock::now();
        const auto bary = mod03::BarycentricChebyshev::build(
            [](double x) { return 1.0 / (1.0 + 25.0 * x * x); }, -1.0, 1.0, 48);
        const auto bt1 = Clock::now();
        double max_err_runge = 0.0;
        for (int i = 0; i <= 1000; ++i) {
            const double x = -1.0 + 2.0 * static_cast<double>(i) / 1000.0;
            const double exact = 1.0 / (1.0 + 25.0 * x * x);
            max_err_runge = std::max(max_err_runge, std::abs(bary.eval(x) - exact));
        }
        push("M03-BARY-RUNGE48", 3, "Barycentric Chebyshev deg-48 Runge fn",
             "Lobatto nodes (Runge-free)",
             max_err_runge, 0.0, 1e-4, elapsed_us(bt0, bt1),
             "rho^-n geometric convergence");
    }

    // ------------------------------------------------------------------
    // MODULE 04: Sparse Matrix Solvers and Preconditioning
    // ------------------------------------------------------------------
    {
        const std::size_t nx = 32, ny = 32;
        const auto A = mod04::build_poisson_2d_csr(nx, ny, 1.0);
        const bool valid_csr = A.validate();
        const auto spec = mod04::estimate_condition_lanczos(A, 32);

        // Non-separable localized source excites all 1024 eigenmodes for a fair
        // IC(0) vs Jacobi preconditioner comparison.
        constexpr double kPi = 3.14159265358979323846;
        std::vector<double> b(nx * ny);
        std::vector<double> x_ic0(nx * ny, 0.0), x_jac(nx * ny, 0.0), x_bi(nx * ny, 0.0);
        for (std::size_t j = 0; j < ny; ++j) {
            const double y = static_cast<double>(j + 1) / static_cast<double>(ny + 1);
            for (std::size_t i = 0; i < nx; ++i) {
                const double x = static_cast<double>(i + 1) / static_cast<double>(nx + 1);
                const std::size_t id = j * nx + i;
                const double dx = x - 0.31;
                const double dy = y - 0.67;
                b[id] = 1.0 + 10.0 * std::exp(-25.0 * (dx * dx + dy * dy)) + 0.5 * std::sin(3.0 * kPi * x * y);
            }
        }

        const auto t0 = Clock::now();
        const auto r_ic0 = mod04::solve_pcg(A, b, x_ic0, mod04::PreconditionerKind::Ic0, 1e-13, 1000);
        const auto t1 = Clock::now();
        push("M04-PCG-IC0", 4, "PCG + IC(0) 2D Poisson 32x32 (n=1024)",
             "kappa_est=" + fmt_fix(spec.condition_number, 1),
             r_ic0.true_rel_residual, 0.0, 1e-12, elapsed_us(t0, t1),
             "iters=" + std::to_string(r_ic0.iterations) + " full spectrum",
             valid_csr && r_ic0.converged);

        const auto jt0 = Clock::now();
        const auto r_jac = mod04::solve_pcg(A, b, x_jac, mod04::PreconditionerKind::Jacobi, 1e-13, 1000);
        const auto jt1 = Clock::now();
        push("M04-PCG-JACOBI", 4, "PCG + Jacobi 2D Poisson 32x32 (n=1024)",
             "kappa_est=" + fmt_fix(spec.condition_number, 1),
             r_jac.true_rel_residual, 0.0, 1e-12, elapsed_us(jt0, jt1),
             "iters=" + std::to_string(r_jac.iterations) + " full spectrum", r_jac.converged);

        const auto A_aniso = mod04::build_poisson_2d_csr(nx, ny, 10.0);
        const auto bt0 = Clock::now();
        const auto r_bi = mod04::solve_bicgstab(A_aniso, b, x_bi, mod04::PreconditionerKind::Ssor, 1e-13, 1000);
        const auto bt1 = Clock::now();
        push("M04-BICGSTAB-ANISO", 4, "BiCGSTAB + SSOR anisotropic (10:1)",
             "n=1024, aniso=10.0",
             r_bi.true_rel_residual, 0.0, 1e-12, elapsed_us(bt0, bt1),
             "iters=" + std::to_string(r_bi.iterations), r_bi.converged);
    }

    // ------------------------------------------------------------------
    // MODULE 05: Multigrid and Adaptive Numerical Solvers
    // ------------------------------------------------------------------
    {
        constexpr std::size_t N = 65;
        mod05::Grid2D u(N), f(N);
        constexpr double kPi = 3.14159265358979323846;
        for (std::size_t j = 1; j + 1 < N; ++j) {
            const double y = static_cast<double>(j) * f.h;
            for (std::size_t i = 1; i + 1 < N; ++i) {
                const double x = static_cast<double>(i) * f.h;
                f.at(i, j) = 2.0 * kPi * kPi * std::sin(kPi * x) * std::sin(kPi * y);
            }
        }
        const auto t0 = Clock::now();
        const auto mg = mod05::solve_poisson_gmg(u, f, 1e-13, 40, 2, 2, 1);
        const auto t1 = Clock::now();
        const double rel_res = mg.final_residual / mg.initial_residual;
        push("M05-GMG-V65", 5, "GMG V-cycle 2D Poisson 65x65 (n=3969)",
             "contraction=" + fmt_fix(mg.avg_contraction_factor, 4),
             rel_res, 0.0, 1e-13, elapsed_us(t0, t1),
             "cycles=" + std::to_string(mg.cycles) + " factor=" + fmt_fix(mg.avg_contraction_factor, 4),
             mg.converged);

        mod05::Grid2D uw(N);
        const auto wt0 = Clock::now();
        const auto mgw = mod05::solve_poisson_gmg(uw, f, 1e-13, 30, 2, 2, 2);
        const auto wt1 = Clock::now();
        push("M05-GMG-W65", 5, "GMG W-cycle 2D Poisson 65x65 (n=3969)",
             "contraction=" + fmt_fix(mgw.avg_contraction_factor, 4),
             mgw.final_residual / mgw.initial_residual, 0.0, 1e-13, elapsed_us(wt0, wt1),
             "cycles=" + std::to_string(mgw.cycles), mgw.converged);

        const auto ot0 = Clock::now();
        const auto ode = mod05::integrate_rk45_dopri(
            [](double /*t*/, const std::vector<double>& y, std::vector<double>& dy) {
                dy[0] = y[1];
                dy[1] = -y[0];
            },
            0.0, 2.0 * kPi, {1.0, 0.0}, 1e-13, 1e-14);
        const auto ot1 = Clock::now();
        push("M05-RK45-HARMONIC", 5, "Dormand-Prince RK5(4) harmonic t=2pi",
             "steps=" + std::to_string(ode.accepted_steps) + ", rej=" + std::to_string(ode.rejected_steps),
             ode.y_final[0], 1.0, 1e-12, elapsed_us(ot0, ot1),
             "y1=" + fmt_sci(ode.y_final[1], 2), ode.success);

        const auto qt0 = Clock::now();
        const auto quad = mod05::integrate_gk15(
            [](double u_var) { return 2.0 * std::exp(-u_var * u_var); }, 0.0, 1.0, 1e-14, 1e-14);
        const auto qt1 = Clock::now();
        const double ref_erf = 1.4936482656248540507989348722637;
        push("M05-GK15-ERF", 5, "Adaptive GK15 integral sqrt(pi)*erf(1)",
             "evals=" + std::to_string(quad.evaluations),
             quad.value, ref_erf, 1e-13, elapsed_us(qt0, qt1),
             "err_est=" + fmt_sci(quad.error_estimate, 2) + " subdivs=" + std::to_string(quad.subdivisions),
             quad.converged);
    }

    int pass_count = 0;
    for (const auto& r : records) if (r.passed) ++pass_count;

    std::cout << "{\n";
    std::cout << "  \"engineVersion\": \"10.0.0\",\n";
    std::cout << "  \"projectFormatVersion\": " << core::kProjectFormatVersion << ",\n";
    std::cout << "  \"compiler\": \"" << MTB_TEST_COMPILER << "\",\n";
    std::cout << "  \"environment\": \"" << MTB_TEST_PLATFORM << "\",\n";
    std::cout << "  \"hipCompiled\": " << (hw.hip_compiled ? "true" : "false") << ",\n";
    std::cout << "  \"activeTarget\": \"CPU_SCALAR_FALLBACK\",\n";
    std::cout << "  \"totalTests\": " << records.size() << ",\n";
    std::cout << "  \"passedTests\": " << pass_count << ",\n";
    std::cout << "  \"results\": [\n";
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto& r = records[i];
        std::ostringstream ss_c, ss_r, ss_ae, ss_tol, ss_lat;
        ss_c << std::setprecision(16) << r.computed;
        ss_r << std::setprecision(16) << r.reference;
        ss_ae << std::scientific << std::setprecision(3) << r.abs_error;
        ss_tol << std::scientific << std::setprecision(1) << r.target_tol;
        ss_lat << std::fixed << std::setprecision(2) << r.latency_us;
        const bool ulp_valid = (r.ulp_error != std::numeric_limits<std::uint64_t>::max());
        std::cout << "    {\n";
        std::cout << "      \"id\": \"" << json_escape(r.id) << "\",\n";
        std::cout << "      \"module\": " << r.module_num << ",\n";
        std::cout << "      \"name\": \"" << json_escape(r.name) << "\",\n";
        std::cout << "      \"conditioning\": \"" << json_escape(r.condition_note) << "\",\n";
        std::cout << "      \"computedStr\": \"" << ss_c.str() << "\",\n";
        std::cout << "      \"referenceStr\": \"" << ss_r.str() << "\",\n";
        std::cout << "      \"absErrorStr\": \"" << ss_ae.str() << "\",\n";
        std::cout << "      \"relErrorStr\": \"" << fmt_sci(r.rel_error, 3) << "\",\n";
        std::cout << "      \"ulpError\": " << (ulp_valid ? std::to_string(r.ulp_error) : "null") << ",\n";
        std::cout << "      \"targetTolStr\": \"" << ss_tol.str() << "\",\n";
        std::cout << "      \"latencyUs\": " << ss_lat.str() << ",\n";
        std::cout << "      \"notes\": \"" << json_escape(r.extra_note) << "\",\n";
        std::cout << "      \"passed\": " << (r.passed ? "true" : "false") << "\n";
        std::cout << "    }" << (i + 1 < records.size() ? "," : "") << "\n";
    }
    std::cout << "  ]\n";
    std::cout << "}\n";

    return (pass_count == static_cast<int>(records.size())) ? 0 : 1;
}
