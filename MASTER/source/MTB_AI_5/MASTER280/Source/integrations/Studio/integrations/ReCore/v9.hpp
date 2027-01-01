// © 2026 MTBSTUDIOX
#pragma once
#include "core.hpp"
namespace mtb::recore {
// For authorised projects. Pass the document, a new sibling folder and a stable
// project key. Keys for catalogue items are the decimal strings of their
// original V9 IDs.
Job inventoryV9(const fs::path &document, const fs::path &destination,
                const std::string &target);
Revision commitV9(const Job &, Host);
} // namespace mtb::recore
