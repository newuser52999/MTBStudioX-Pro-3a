#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
namespace mtb::dual {
struct Reply {
  std::string text, source;
};
// The callback must use the selected local, managed model. No remote fallback.
using Ask = std::function<std::string(bool phi, const std::string &question,
                                      const std::string &saved)>;
struct Session;
using Handle = std::shared_ptr<Session>;
Handle create(const std::filesystem::path &directory, Ask ask);
bool reserved(const std::string &prompt);
Reply execute(const Handle &, const std::string &scope,
              const std::string &prompt);
std::string saved_context(const Handle &, const std::string &scope,
                          const std::string &prompt);
} // namespace mtb::dual
