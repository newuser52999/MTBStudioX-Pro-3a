#pragma once
#include "clone_request.hpp"
namespace mtb::clone {
 
enum class Provider { none, native, local_ai, online_ai };
struct ProviderRequest { Mode mode; bool native_ready; bool local_ai_ready; bool online_ready; bool online_allowed; };
constexpr Provider route(ProviderRequest r) noexcept {
 switch(r.mode) {
 case Mode::Local: return r.native_ready ? Provider::native : Provider::none;
 case Mode::AI: case Mode::Hybrid:
 if(r.mode==Mode::Hybrid && r.native_ready) return Provider::native;
 if(r.local_ai_ready) return Provider::local_ai;
 if(r.online_ready && r.online_allowed) return Provider::online_ai;
 return Provider::none;
 }
 return Provider::none;
}
}
