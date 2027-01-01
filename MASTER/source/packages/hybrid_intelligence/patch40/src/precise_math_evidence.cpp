#include "mtbx/hi/precise_math_evidence.hpp"
#include "mtbx/hi/precise_math.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

namespace mtbx::hi::precise {
namespace {

struct Pair { double hi; double lo; };
struct ReferenceRow { double x; Pair sqrt_x; Pair exp_x8; Pair log_x; Pair inv_x; };
#include "precise_math_reference.inc"

constexpr std::size_t kRows = sizeof(kReferenceRows) / sizeof(kReferenceRows[0]);
constexpr std::size_t kValues = kRows * 4u;
constexpr int kPassesPerRun = 200;

using Results = std::array<DD, kValues>;

void compute(MathTier tier, Results& out) noexcept {
    for (std::size_t i = 0; i < kRows; ++i) {
        const double x = kReferenceRows[i].x;
        if (tier == MathTier::Double) {
            out[4 * i + 0] = DD(std::sqrt(x));
            out[4 * i + 1] = DD(std::exp(x / 8.0));
            out[4 * i + 2] = DD(std::log(x));
            out[4 * i + 3] = DD(1.0 / x);
        } else {
            out[4 * i + 0] = dd_sqrt(DD(x));
            out[4 * i + 1] = dd_exp(dd_ldexp(DD(x), -3));
            out[4 * i + 2] = dd_log(DD(x));
            out[4 * i + 3] = DD(1.0) / DD(x);
        }
    }
}

double worst_error(const Results& r) noexcept {
    double worst = 0.0;
    for (std::size_t i = 0; i < kRows; ++i) {
        const ReferenceRow& row = kReferenceRows[i];
        const Pair want[4] = {row.sqrt_x, row.exp_x8, row.log_x, row.inv_x};
        for (std::size_t k = 0; k < 4u; ++k) {
            const double e = dd_rel_err(r[4 * i + k], DD(want[k].hi, want[k].lo));
            worst = std::isfinite(e) ? std::max(worst, e) : HUGE_VAL;
        }
    }
    return worst;
}

}  // namespace

AccuracyReport measure_tier(MathTier tier, std::uint32_t repetitions) {
    AccuracyReport rep{};
    rep.tier = tier;
    rep.repetitions = std::max<std::uint32_t>(repetitions, 3u);
    rep.checks = static_cast<std::uint32_t>(kValues);

    Results first{}, second{};
    compute(tier, first);
    compute(tier, second);
    rep.deterministic = std::memcmp(first.data(), second.data(), sizeof(Results)) == 0;
    rep.max_rel_error = worst_error(first);

    std::vector<double> ms;
    ms.reserve(rep.repetitions);
    volatile double sink = 0.0;
    Results tmp{};
    for (std::uint32_t r = 0; r < rep.repetitions; ++r) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int p = 0; p < kPassesPerRun; ++p) {
            compute(tier, tmp);
            sink = sink + tmp[static_cast<std::size_t>(p) % kValues].hi;
        }
        const auto t1 = std::chrono::steady_clock::now();
        ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
    std::sort(ms.begin(), ms.end());
    const auto idx = static_cast<std::size_t>(std::ceil(0.95 * static_cast<double>(ms.size()))) - 1u;
    rep.p95_latency_ms = ms[std::min(idx, ms.size() - 1u)];
    return rep;
}

selector::BenchmarkEvidence to_evidence(const AccuracyReport& report, double error_target,
                                        std::uint64_t now_ns) {
    selector::BenchmarkEvidence e{};
    e.algorithm_id = std::string(report.tier == MathTier::Double ? kDoubleId : kDoubleDoubleId);
    e.backend = selector::Backend::Cpu;  // no GPU path for this maths yet
    e.p95_latency_ms = report.p95_latency_ms;
    const bool meets = std::isfinite(report.max_rel_error) && report.max_rel_error <= error_target;
    e.quality_score = meets ? 1.0
                    : (std::isfinite(report.max_rel_error) && report.max_rel_error > 0.0
                           ? std::clamp(error_target / report.max_rel_error, 0.0, 1.0) : 0.0);
    e.estimated_peak_memory_bytes = 3u * sizeof(Results);
    e.sample_count = report.repetitions;
    e.measured_at_ns = now_ns;
    e.correctness_passed = meets;
    e.deterministic = report.deterministic;
    return e;
}

selector::Selection choose_math_tier(double error_target, const selector::RuntimeCapabilities& caps,
                                     std::uint64_t now_ns) {
    if (!(error_target > 0.0) || !std::isfinite(error_target)) return {};
    std::vector<selector::BenchmarkEvidence> candidates;
    for (const MathTier t : {MathTier::Double, MathTier::DoubleDouble})
        candidates.push_back(to_evidence(measure_tier(t), error_target, now_ns));
    return selector::select(candidates, caps);
}

}  // namespace mtbx::hi::precise
