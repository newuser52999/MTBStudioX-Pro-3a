// Copyright 2026 MTBSTUDIOX
#pragma once
#include <filesystem>
#include <string>
namespace mtb::own {
struct Reply {
  std::string text, source;
};
bool reserved(const std::string &prompt);
Reply answer(const std::string &prompt, const std::filesystem::path &directory,
             int studio);
} // namespace mtb::own
