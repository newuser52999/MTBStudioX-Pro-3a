#pragma once
// MTB Hybrid Intelligence, Patch 40: lets the AI choose its maths precision
// from measured evidence, through the existing Patch 30 algorithm selector.
#include "mtbx/hi/algorithm_selector.hpp"
#include <cstdint>
#include <string_view>

namespace mtbx::hi::precise {

enum class MathTier : std::uint8_t { Double, DoubleDouble };

inline constexpr std::string_view kDoubleId = "math.double.ieee754";
inline constexpr std::string_view kDoubleDoubleId = "math.double_double.qd";

struct AccuracyReport {
    MathTier tier{MathTier::Double};
    double max_rel_error{0.0};      // worst error vs the 60-digit reference table
    std::uint32_t checks{0};        // number of reference values compared
    std::uint32_t repetitions{0};   // timed runs
    double p95_latency_ms{0.0};     // per timed run (whole table, many passes)
    bool deterministic{false};      // two runs gave bit-identical results
};

// Runs the tier over the built-in reference table (sqrt, exp, log, reciprocal).
[[nodiscard]] AccuracyReport measure_tier(MathTier tier, std::uint32_t repetitions = 9);

// Turns a measurement into Patch 30 evidence. A tier is "correct" only if its
// measured worst error is <= error_target.
[[nodiscard]] selector::BenchmarkEvidence to_evidence(const AccuracyReport& report,
                                                      double error_target,
                                                      std::uint64_t now_ns);

// Measures both tiers and asks the Patch 30 selector for the fastest tier that
// meets error_target. Returns an empty choice for an invalid target (<= 0 or NaN).
[[nodiscard]] selector::Selection choose_math_tier(double error_target,
                                                   const selector::RuntimeCapabilities& caps,
                                                   std::uint64_t now_ns);

}  // namespace mtbx::hi::precise
