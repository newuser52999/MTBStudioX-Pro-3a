#pragma once
#include "mtb_math_types.hpp"
namespace mtbx::h25 {
// Link this target alone in simulation/render loops. It cannot call H2.4 DD.
// Fixed work bound, no allocation, no automatic escalation, approximate result.
// Existing HM_AML_V10 domain-specific kernels remain the caller's responsibility.
[[nodiscard]] Result fast_rt(const Request&) noexcept;
[[nodiscard]] Result fast_rt_checked(const Request&) noexcept;
}
