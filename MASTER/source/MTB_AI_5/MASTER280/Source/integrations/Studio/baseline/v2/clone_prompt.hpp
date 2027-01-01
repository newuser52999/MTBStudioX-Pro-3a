#pragma once
#include "clone_provider.hpp"
#include <cstddef>
#include <vector>
namespace mtb::clone {
enum class Intent { retain, redesign, replace, generate };
struct Instruction { Intent intent; std::string target; std::string description; };
struct PromptPlan { Request request; std::vector<Instruction> instructions; };
enum class PromptError { none, invalid_request, too_large, invalid_instruction, unavailable_provider };
struct PromptResult { PromptError error; Provider provider; };
inline PromptResult prepare_prompt(const PromptPlan& plan, ProviderRequest capabilities) {
 constexpr std::size_t limit = 16384;
 if (validate(plan.request) != Error::None) return {PromptError::invalid_request, Provider::none};
 if (plan.request.prompt.size() > limit || plan.instructions.size() > 256) return {PromptError::too_large, Provider::none};
 for (const auto& i : plan.instructions) {
  switch(i.intent) { case Intent::retain: case Intent::redesign: case Intent::replace: case Intent::generate: break; default: return {PromptError::invalid_instruction, Provider::none}; }
  if (i.target.empty() || i.target.find('\0') != std::string::npos || i.description.find('\0') != std::string::npos) return {PromptError::invalid_instruction, Provider::none};
  if (i.target.size() > limit || i.description.size() > limit) return {PromptError::too_large, Provider::none};
 }
 if (plan.request.prompt.find('\0') != std::string::npos) return {PromptError::invalid_instruction, Provider::none};
 capabilities.mode = plan.request.mode;
 capabilities.online_allowed = capabilities.online_allowed && plan.request.allow_online;
 const auto p = route(capabilities);
 return {p == Provider::none ? PromptError::unavailable_provider : PromptError::none, p};
}
}
