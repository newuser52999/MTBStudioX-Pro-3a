#pragma once
// MTB H2.5 — common typed result, no dependency on an exact runtime.
#include <cstddef>
#include <cstdint>
#include <limits>
namespace mtbx::h25 {
enum class Operation : std::uint8_t { Sum, Dot, Norm2, Expm1, Log1p, Hypot, Multiply };
enum class Tier : std::uint8_t { FastRT, Guarded, ExactDD };
enum class Status : std::uint8_t {
    Approximate, EstimateAccepted, ExactReference, InvalidInput, NonFinite,
    RangeError, NeedsOffline, TierForbidden, TooLarge
};
struct Pair { double hi=0.0,lo=0.0; };
struct Request {
    Operation operation=Operation::Sum;
    const double* a=nullptr;
    const double* b=nullptr;
    std::size_t count=0;
};
struct Result {
    Pair value{};
    Tier used=Tier::FastRT;
    Status status=Status::InvalidInput;
    // Guarded diagnostic only: conservative practical estimate, not proof.
    double relative_estimate=std::numeric_limits<double>::quiet_NaN();
    bool escalated=false;
    [[nodiscard]] bool usable() const noexcept {
        return status==Status::Approximate || status==Status::EstimateAccepted ||
               status==Status::ExactReference;
    }
};
inline constexpr std::size_t max_rt_values=4096;
inline constexpr std::size_t max_guarded_values=4096;
inline constexpr std::size_t max_offline_values=1048576;
[[nodiscard]] inline bool valid_shape(const Request& r) noexcept {
    switch(r.operation) {
        case Operation::Sum:
        case Operation::Norm2: return r.count==0 || r.a!=nullptr;
        case Operation::Dot: return r.count==0 || (r.a!=nullptr && r.b!=nullptr);
        case Operation::Expm1:
        case Operation::Log1p: return r.count==1 && r.a!=nullptr;
        case Operation::Hypot:
        case Operation::Multiply: return r.count==1 && r.a!=nullptr && r.b!=nullptr;
    }
    return false;
}
[[nodiscard]] inline bool uses_b(Operation op) noexcept {
    return op==Operation::Dot || op==Operation::Hypot || op==Operation::Multiply;
}
}
