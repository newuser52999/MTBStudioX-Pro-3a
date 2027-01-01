#pragma once
#include "hybrid_lifecycle.hpp"
#include <array>
namespace mtbx::hybrid {
struct BackendOption { PhysicsBackend value; const char* label; bool enabled; bool selected; };
// Host GUI binding: resolve session on each call, never retain a session pointer.
class PhysicsSettingsUI {
 Sessions& sessions_;
public:
 explicit PhysicsSettingsUI(Sessions& sessions):sessions_(sessions){}
 std::array<BackendOption,4> options(Engine engine) {
  auto& p=sessions_.get(engine);
  std::array<BackendOption,4> result{{
   {PhysicsBackend::mtbx_automatic,"MTBX Automatic",false,false},
   {PhysicsBackend::mtbx_discrete,"MTBX Discrete",false,false},
   {PhysicsBackend::mtbx_continuous,"MTBX Continuous",false,false},
   {PhysicsBackend::external,"External Physics",false,false}}};
  for(auto& option:result){option.enabled=p.backend_available(option.value);option.selected=p.backend()==option.value;}
  return result;
 }
 void select(Engine engine,PhysicsBackend backend){sessions_.get(engine).select_backend(backend);}
 std::string export_settings(Engine engine){return sessions_.get(engine).export_config();}
 void apply_settings(Engine engine,const std::string& config){sessions_.get(engine).import_config(config);}
};
}
