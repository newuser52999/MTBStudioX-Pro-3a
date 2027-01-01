#include "mtbx/hi/precise_math.hpp"
#include "mtbx/hi/precise_math_evidence.hpp"
#include <cmath>
#include <iostream>
using namespace mtbx::hi;
using namespace mtbx::hi::precise;

int main() {
    int checks = 0;
    auto need = [&checks](bool ok, int code, const char* what) {
        ++checks;
        if (!ok) std::cerr << "FAILED " << code << ": " << what << "\n";
        return ok ? 0 : code;
    };
    int rc = 0;
    // Core accuracy against known constants.
    if ((rc = need(dd_rel_err(dd_sqrt(DD(2.0)), kSqrt2) < 1e-30, 1, "sqrt(2)"))) return rc;
    if ((rc = need(dd_rel_err(dd_exp(DD(1.0)), kE) < 1e-30, 2, "exp(1)"))) return rc;
    if ((rc = need(dd_rel_err(dd_log(DD(2.0)), kLn2) < 1e-30, 3, "log(2)"))) return rc;
    if ((rc = need(dd_rel_err(DD(1.0) / DD(3.0) * DD(3.0), DD(1.0)) < 1e-31, 4, "1/3*3"))) return rc;
    if ((rc = need(dd_to_string(kSqrt2, 32) == "1.4142135623730950488016887242097e+00", 5, "to_string"))) return rc;
    // Cancellation: plain double sum gives 0 here; compensated sums keep the 1.
    const double big[] = {1e16, 1.0, -1e16};
    if ((rc = need(sum_neumaier(big) == 1.0, 6, "neumaier"))) return rc;
    if ((rc = need(sum_dd(big).hi == 1.0, 7, "dd sum"))) return rc;
    // Edge cases.
    if ((rc = need(std::isnan(dd_sqrt(DD(-1.0)).hi), 8, "sqrt(-1) is NaN"))) return rc;
    if ((rc = need(std::isinf(dd_exp(DD(800.0)).hi), 9, "exp overflow is inf"))) return rc;
    if ((rc = need(dd_exp(DD(-800.0)).hi == 0.0, 10, "exp underflow is 0"))) return rc;
    if ((rc = need(std::isnan(dd_log(DD(0.0)).hi), 11, "log(0) is NaN"))) return rc;
    if ((rc = need(dd_rel_err(dd_pow(DD(2.0), -3LL), DD(0.125)) == 0.0, 12, "pow(2,-3)"))) return rc;

    // Measured tiers over the 60-digit reference table.
    const AccuracyReport fast = measure_tier(MathTier::Double);
    const AccuracyReport precise = measure_tier(MathTier::DoubleDouble);
    std::cout << "double        worst error " << fast.max_rel_error << ", p95 " << fast.p95_latency_ms << " ms\n";
    std::cout << "double-double worst error " << precise.max_rel_error << ", p95 " << precise.p95_latency_ms << " ms\n";
    if ((rc = need(precise.max_rel_error < 1e-29, 13, "double-double beats 1e-29 on table"))) return rc;
    if ((rc = need(fast.max_rel_error > 1e-25 && fast.max_rel_error < 1e-15, 14, "double is ~1e-16"))) return rc;
    if ((rc = need(fast.deterministic && precise.deterministic, 15, "deterministic"))) return rc;
    if ((rc = need(fast.checks == 256u, 16, "256 reference values"))) return rc;

    // The AI's choice through the Patch 30 selector.
    selector::RuntimeCapabilities caps{};
    caps.cpu_available = true; caps.require_determinism = true; caps.min_samples = 3u;
    const auto strict = choose_math_tier(1e-25, caps, 1u);
    if ((rc = need(strict.chosen && strict.chosen->algorithm_id == kDoubleDoubleId, 17, "1e-25 picks double-double"))) return rc;
    bool double_rejected = false;
    for (const auto& d : strict.decisions)
        if (d.algorithm_id == kDoubleId && d.reason == selector::RejectReason::FailedCorrectness) double_rejected = true;
    if ((rc = need(double_rejected, 18, "1e-25 rejects double as FailedCorrectness"))) return rc;
    const auto loose = choose_math_tier(1e-12, caps, 1u);
    if ((rc = need(loose.chosen && loose.chosen->algorithm_id == kDoubleId, 19, "1e-12 picks faster double"))) return rc;
    if ((rc = need(!choose_math_tier(0.0, caps, 1u).chosen && !choose_math_tier(NAN, caps, 1u).chosen, 20, "bad target"))) return rc;
    const auto impossible = choose_math_tier(1e-40, caps, 1u);
    if ((rc = need(!impossible.chosen, 21, "1e-40 is honestly unmet"))) return rc;
    selector::RuntimeCapabilities no_cpu = caps; no_cpu.cpu_available = false;
    if ((rc = need(!choose_math_tier(1e-25, no_cpu, 1u).chosen, 22, "no CPU, no choice"))) return rc;

    std::cout << "precise_math_tests: " << checks << " checks passed\n";
    return 0;
}
