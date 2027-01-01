// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <filesystem>
#include <optional>
#include <string>

namespace mtb::math10::book {
// Only handles explicit local lookups. A disengaged result means another route.
std::optional<std::string> query(const std::string &prompt,
                                 const std::filesystem::path &profile = {});
} // namespace mtb::math10::book
