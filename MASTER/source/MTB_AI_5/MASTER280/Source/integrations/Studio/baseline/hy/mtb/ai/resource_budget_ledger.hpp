#pragma once
// MTBStudioX Pro V33 — bounded shared-memory / UMA resource budget ledger.
// Accounting only: it does not query hardware or allocate the represented memory.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mtb::resources {

enum class Category : std::uint8_t {
    Rendering, Physics, AIModels, AIWorkingSet, Assets, Animation,
    AudioVideo, Simulation, CloneOperations, Cache, Other, Count
};

enum class Pressure : std::uint8_t { Normal, Elevated, High, Critical };

inline constexpr std::size_t kCategoryCount =
    static_cast<std::size_t>(Category::Count);

inline constexpr std::size_t index(Category c) noexcept {
    return static_cast<std::size_t>(c);
}

struct Config {
    std::uint64_t physicalBudgetBytes{32ULL * 1024ULL * 1024ULL * 1024ULL};
    std::uint64_t usableBudgetBytes{28ULL * 1024ULL * 1024ULL * 1024ULL};
    std::uint64_t warningBytes{22ULL * 1024ULL * 1024ULL * 1024ULL};
    std::uint64_t highBytes{25ULL * 1024ULL * 1024ULL * 1024ULL};
    std::uint64_t criticalBytes{27ULL * 1024ULL * 1024ULL * 1024ULL};
    std::uint64_t defaultCategoryLimitBytes{0}; // zero means no category-specific limit
};

struct Reservation {
    std::uint64_t id{0};
    Category category{Category::Other};
    std::uint64_t bytes{0};
    std::string owner;
};

struct Snapshot {
    std::uint64_t physicalBudgetBytes{0};
    std::uint64_t usableBudgetBytes{0};
    std::uint64_t reservedBytes{0};
    std::uint64_t availableBytes{0};
    std::uint64_t peakReservedBytes{0};
    Pressure pressure{Pressure::Normal};
    std::vector<std::uint64_t> categoryBytes;
    std::vector<std::uint64_t> categoryLimits;
    std::size_t activeReservations{0};
};

enum class ReserveError : std::uint8_t {
    None, InvalidRequest, UnknownCategory, DuplicateOwnerId,
    TotalBudgetExceeded, CategoryBudgetExceeded, InvalidConfiguration
};

struct ReserveResult {
    ReserveError error{ReserveError::None};
    std::uint64_t reservationId{0};
    explicit operator bool() const noexcept { return error == ReserveError::None; }
};

class ResourceBudgetLedger {
public:
    explicit ResourceBudgetLedger(Config config = {}) : config_(config) {
        validConfig_ = valid(config_);
    }

    static bool valid(const Config& c) noexcept {
        return c.physicalBudgetBytes > 0 &&
               c.usableBudgetBytes > 0 &&
               c.usableBudgetBytes <= c.physicalBudgetBytes &&
               c.warningBytes <= c.highBytes &&
               c.highBytes <= c.criticalBytes &&
               c.criticalBytes <= c.usableBudgetBytes;
    }

    bool setCategoryLimit(Category category, std::uint64_t bytes) {
        if (!validCategory(category)) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        if (!validConfig_ || bytes > config_.usableBudgetBytes) return false;
        const auto used = categoryBytes_[index(category)];
        if (bytes != 0 && used > bytes) return false;
        categoryLimits_[index(category)] = bytes;
        return true;
    }

    ReserveResult reserve(Category category, std::uint64_t bytes,
                          const std::string& owner) {
        if (!validCategory(category)) return {ReserveError::UnknownCategory, 0};
        if (bytes == 0 || owner.empty()) return {ReserveError::InvalidRequest, 0};
        std::lock_guard<std::mutex> lock(mutex_);
        if (!validConfig_) return {ReserveError::InvalidConfiguration, 0};
        if (ownerToId_.contains(owner)) return {ReserveError::DuplicateOwnerId, 0};

        if (bytes > config_.usableBudgetBytes -
                        std::min(reservedBytes_, config_.usableBudgetBytes))
            return {ReserveError::TotalBudgetExceeded, 0};

        const auto catIndex = index(category);
        const auto limit = categoryLimits_[catIndex] != 0
            ? categoryLimits_[catIndex] : config_.defaultCategoryLimitBytes;
        if (limit != 0 &&
            bytes > limit - std::min(categoryBytes_[catIndex], limit))
            return {ReserveError::CategoryBudgetExceeded, 0};

        if (nextId_ == 0 || nextId_ == std::numeric_limits<std::uint64_t>::max())
            return {ReserveError::InvalidConfiguration, 0};

        const auto id = nextId_++;
        Reservation record{id, category, bytes, owner};
        reservations_.emplace(id, record);
        ownerToId_.emplace(owner, id);
        reservedBytes_ += bytes;
        categoryBytes_[catIndex] += bytes;
        peakReservedBytes_ = std::max(peakReservedBytes_, reservedBytes_);
        return {ReserveError::None, id};
    }

    bool release(std::uint64_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = reservations_.find(id);
        if (it == reservations_.end()) return false;
        const auto catIndex = index(it->second.category);
        reservedBytes_ -= it->second.bytes;
        categoryBytes_[catIndex] -= it->second.bytes;
        ownerToId_.erase(it->second.owner);
        reservations_.erase(it);
        return true;
    }

    bool releaseOwner(const std::string& owner) {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto ownerIt = ownerToId_.find(owner);
        if (ownerIt == ownerToId_.end()) return false;
        const auto it = reservations_.find(ownerIt->second);
        if (it == reservations_.end()) return false;
        const auto catIndex = index(it->second.category);
        reservedBytes_ -= it->second.bytes;
        categoryBytes_[catIndex] -= it->second.bytes;
        reservations_.erase(it);
        ownerToId_.erase(ownerIt);
        return true;
    }

    std::optional<Reservation> find(std::uint64_t id) const {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = reservations_.find(id);
        if (it == reservations_.end()) return std::nullopt;
        return it->second;
    }

    Snapshot snapshot() const {
        std::lock_guard<std::mutex> lock(mutex_);
        Snapshot out;
        out.physicalBudgetBytes = config_.physicalBudgetBytes;
        out.usableBudgetBytes = config_.usableBudgetBytes;
        out.reservedBytes = reservedBytes_;
        out.availableBytes = config_.usableBudgetBytes -
            std::min(reservedBytes_, config_.usableBudgetBytes);
        out.peakReservedBytes = peakReservedBytes_;
        out.activeReservations = reservations_.size();
        out.categoryBytes.assign(categoryBytes_.begin(), categoryBytes_.end());
        out.categoryLimits.assign(categoryLimits_.begin(), categoryLimits_.end());
        out.pressure = pressureFor(reservedBytes_, config_);
        return out;
    }

    bool validConfiguration() const noexcept { return validConfig_; }

private:
    static bool validCategory(Category c) noexcept {
        return index(c) < kCategoryCount;
    }

    static Pressure pressureFor(std::uint64_t used, const Config& c) noexcept {
        if (used >= c.criticalBytes) return Pressure::Critical;
        if (used >= c.highBytes) return Pressure::High;
        if (used >= c.warningBytes) return Pressure::Elevated;
        return Pressure::Normal;
    }

    mutable std::mutex mutex_;
    Config config_;
    bool validConfig_{false};
    std::array<std::uint64_t, kCategoryCount> categoryBytes_{};
    std::array<std::uint64_t, kCategoryCount> categoryLimits_{};
    std::unordered_map<std::uint64_t, Reservation> reservations_;
    std::unordered_map<std::string, std::uint64_t> ownerToId_;
    std::uint64_t reservedBytes_{0};
    std::uint64_t peakReservedBytes_{0};
    std::uint64_t nextId_{1};
};

} // namespace mtb::resources
