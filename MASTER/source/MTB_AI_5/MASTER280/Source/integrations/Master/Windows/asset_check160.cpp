// © 2026 MTBSTUDIOX. Use the same digest implementation as ReCore.
#include <filesystem>
#include <string>
#include <string_view>
namespace mtb::recore {
std::string sha(const std::filesystem::path &);
}
namespace mtb::hybrid::storage {
bool matches_sha256(const std::filesystem::path &path, std::string_view expected) {
  if (expected.size() != 64) return false;
  try {
    const auto actual = recore::sha(path);
    if (actual.size() != expected.size()) return false;
    for (size_t i = 0; i < actual.size(); ++i) {
      auto c = expected[i];
      if (c >= 'A' && c <= 'F') c = char(c + ('a' - 'A'));
      if (c != actual[i]) return false;
    }
    return true;
  } catch (...) {
    return false;
  }
}
}
