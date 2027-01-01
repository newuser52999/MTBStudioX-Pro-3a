#pragma once
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
namespace mtb80 {
// Quote every argument for the Windows CRT, including trailing backslashes.
// The executable is passed separately, with no command interpreter.
inline std::wstring quoted_arg(std::wstring_view value) {
  std::wstring result = L"\"";
  size_t slashes = 0;
  for (auto ch : value) {
    if (!ch)
      throw std::invalid_argument("embedded null");
    if (ch == L'\\') {
      ++slashes;
      continue;
    }
    result.append(ch == L'"' ? 2 * slashes + 1 : slashes, L'\\');
    result.push_back(ch);
    slashes = 0;
  }
  result.append(2 * slashes, L'\\');
  result.push_back(L'"');
  return result;
}
inline std::wstring command(const std::wstring &exe,
                            const std::vector<std::wstring> &args) {
  auto line = quoted_arg(exe);
  for (const auto &arg : args)
    line += L" " + quoted_arg(arg);
  line += L" --windows";
  if (line.size() >= 32767)
    throw std::length_error("Windows command length");
  return line;
}
} // namespace mtb80
