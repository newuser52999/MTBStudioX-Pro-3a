// © 2026 MTBSTUDIOX
#pragma once
#include "../../WindowsNext/Source/Core/mtb_save_reopen_export.hpp"

namespace mtb::save {
// Separate local recovery store. The editable project and each restored
// manifest continue to use the V9 reader and writer from Core V40.
struct Stats {
  std::uint64_t logical = 0, stored = 0, blocks = 0, reused = 0, compressed = 0,
                files = 0;
};
struct History {
  fs::path directory;
  explicit History(fs::path p) : directory(std::move(p)) {}
  static constexpr std::size_t block = 256 * 1024;
  static constexpr std::uint64_t maxLogical = 128ull << 30;
  static bool valid_name(const std::string &);
  std::vector<std::string> list() const;
  Result checkpoint(const Engine &, const std::string &, Control &,
                    Stats &) const;
  Result restore(const std::string &, const fs::path &fresh, Control &) const;
  // Only use explicitly supplied revisions, newest first. Never replace the
  // damaged source, even when a fallback can be recovered.
  Result recover(const std::vector<std::string> &, const fs::path &fresh,
                 std::string &chosen) const;
};
} // namespace mtb::save
