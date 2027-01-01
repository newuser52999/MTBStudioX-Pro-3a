#pragma once
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// Core: IEEE-754 error metrics (abs/rel/ULP), Project Format v9 manifest,
// on-demand module registry, and 120 Hz frame budget guard.

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mtb::math::core {

inline constexpr std::uint32_t kProjectFormatVersion = 9;
inline constexpr double kFrameBudget120HzMs = 1000.0 / 120.0; // 8.333333... ms

struct ErrorMetrics {
    double computed = 0.0;
    double reference = 0.0;
    double abs_error = 0.0;
    double rel_error = 0.0;
    std::uint64_t ulp_error = 0;
    bool finite_ok = true;
};

// Monotonic signed mapping of IEEE-754 binary64 bit patterns so adjacent
// representable doubles differ by exactly 1 integer step, across +0/-0.
[[nodiscard]] inline std::int64_t to_ordered_int64(double x) noexcept {
    const auto bits = std::bit_cast<std::uint64_t>(x);
    constexpr std::uint64_t kSignMask = 0x8000'0000'0000'0000ULL;
    if ((bits & kSignMask) != 0ULL) {
        return -static_cast<std::int64_t>(bits & ~kSignMask);
    }
    return static_cast<std::int64_t>(bits);
}

[[nodiscard]] inline std::uint64_t ulp_distance(double a, double b) noexcept {
    if (std::isnan(a) || std::isnan(b)) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    if (a == b) {
        return 0ULL; // Handles +0.0 == -0.0
    }
    if (!std::isfinite(a) || !std::isfinite(b)) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    const std::int64_t ia = to_ordered_int64(a);
    const std::int64_t ib = to_ordered_int64(b);
    const std::int64_t diff = (ia >= ib) ? (ia - ib) : (ib - ia);
    return static_cast<std::uint64_t>(diff);
}

[[nodiscard]] inline ErrorMetrics measure_error(double computed, double reference) noexcept {
    ErrorMetrics m{};
    m.computed = computed;
    m.reference = reference;
    if (!std::isfinite(computed) || !std::isfinite(reference)) {
        m.abs_error = std::numeric_limits<double>::quiet_NaN();
        m.rel_error = std::numeric_limits<double>::quiet_NaN();
        m.ulp_error = std::numeric_limits<std::uint64_t>::max();
        m.finite_ok = false;
        return m;
    }
    m.abs_error = std::abs(computed - reference);
    if (reference == 0.0) {
        m.rel_error = (computed == 0.0) ? 0.0 : std::numeric_limits<double>::quiet_NaN();
        m.ulp_error = (computed == 0.0) ? 0ULL : std::numeric_limits<std::uint64_t>::max();
    } else {
        m.rel_error = m.abs_error / std::abs(reference);
        m.ulp_error = ulp_distance(computed, reference);
    }
    m.finite_ok = true;
    return m;
}

// 120 Hz real-time budget guard: lets iterative solvers cooperatively yield
// or cap refinement iterations inside an 8.333 ms simulation frame.
class FrameBudgetGuard {
public:
    explicit FrameBudgetGuard(double budget_ms = kFrameBudget120HzMs) noexcept
        : start_(std::chrono::steady_clock::now()), budget_ms_(budget_ms) {}

    [[nodiscard]] double elapsed_ms() const noexcept {
        const auto now = std::chrono::steady_clock::now();
        return std::chrono::duration<double, std::milli>(now - start_).count();
    }

    [[nodiscard]] bool within_budget(double reserve_ms = 0.0) const noexcept {
        return elapsed_ms() + reserve_ms <= budget_ms_;
    }

private:
    std::chrono::steady_clock::time_point start_;
    double budget_ms_;
};

// Low-memory, on-demand module interface for Project Format v9 integration.
struct ModuleDescriptor {
    std::uint16_t id = 0;
    std::string_view key;
    std::string_view title;
    std::uint32_t format_version = kProjectFormatVersion;
    std::size_t estimated_heap_bytes = 0;
    bool requires_gpu = false;
};

class IMathModule {
public:
    virtual ~IMathModule() = default;
    [[nodiscard]] virtual const ModuleDescriptor& descriptor() const noexcept = 0;
    virtual void release_scratch() noexcept = 0;
};

class OnDemandModuleRegistry {
public:
    using Factory = std::function<std::unique_ptr<IMathModule>()>;

    void register_module(std::string key, Factory factory) {
        if (!factory) {
            throw std::invalid_argument("Module factory cannot be null");
        }
        factories_.insert_or_assign(std::move(key), std::move(factory));
    }

    // Loads module strictly on first access; returns nullptr if unregistered.
    [[nodiscard]] IMathModule* acquire(const std::string& key) {
        if (auto it = loaded_.find(key); it != loaded_.end()) {
            return it->second.get();
        }
        auto fit = factories_.find(key);
        if (fit == factories_.end()) {
            return nullptr;
        }
        auto instance = fit->second();
        IMathModule* ptr = instance.get();
        loaded_.emplace(key, std::move(instance));
        return ptr;
    }

    void unload(const std::string& key) {
        loaded_.erase(key);
    }

    void release_all_scratch() noexcept {
        for (auto& [_, mod] : loaded_) {
            if (mod) {
                mod->release_scratch();
            }
        }
    }

    [[nodiscard]] bool is_loaded(const std::string& key) const noexcept {
        return loaded_.find(key) != loaded_.end();
    }

    [[nodiscard]] std::size_t loaded_count() const noexcept {
        return loaded_.size();
    }

private:
    std::unordered_map<std::string, Factory> factories_;
    std::unordered_map<std::string, std::unique_ptr<IMathModule>> loaded_;
};

} // namespace mtb::math::core
