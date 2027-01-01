#pragma once
#include <filesystem>
#include <string>
#include <vector>
namespace mtb::clone {
enum class Mode { Local, AI, Hybrid };
enum class Scope { Full, Selective };
enum class Error { None, InvalidMode, InvalidScope, MissingSource, MissingDestination, MissingSelection, OnlineConsentRequired };
struct Request {
 Mode mode{Mode::Local};
 Scope scope{Scope::Full};
 std::filesystem::path source, destination;
 std::vector<std::string> selection;
 std::string prompt;
 bool allow_online{false};
 bool online_provider{false};
};
[[nodiscard]] inline Error validate(const Request& r) noexcept {
 switch(r.mode) { case Mode::Local: case Mode::AI: case Mode::Hybrid: break; default: return Error::InvalidMode; }
 switch(r.scope) { case Scope::Full: case Scope::Selective: break; default: return Error::InvalidScope; }
 if(r.source.empty()) return Error::MissingSource;
 if(r.destination.empty()) return Error::MissingDestination;
 if(r.scope == Scope::Selective) {
  if(r.selection.empty()) return Error::MissingSelection;
  for(const auto& item:r.selection) if(item.empty()) return Error::MissingSelection;
 }
 if(r.online_provider && (r.mode == Mode::Local || !r.allow_online)) return Error::OnlineConsentRequired;
 return Error::None;
}
}
