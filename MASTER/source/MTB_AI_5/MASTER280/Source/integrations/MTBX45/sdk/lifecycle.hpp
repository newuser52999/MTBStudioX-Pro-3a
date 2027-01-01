#pragma once
#include "adapter_persistence.hpp"
namespace mtbx::core {
class Lifecycle {
 AdapterRuntime runtime_;
 fs::path native_path_, adapter_path_;
 bool active_=false;
public:
 struct Startup {SettingsOrigin native; AdapterStartup adapter;};
 Lifecycle(fs::path native,fs::path adapter):native_path_(std::move(native)),adapter_path_(std::move(adapter)){
  if(native_path_.empty()||adapter_path_.empty()||fs::absolute(native_path_).lexically_normal()==fs::absolute(adapter_path_).lexically_normal())throw std::invalid_argument("settings paths");
 }
 AdapterRuntime& runtime() noexcept{return runtime_;}
 bool active() const noexcept{return active_;}
 Startup start(){
  if(active_)throw std::logic_error("already started");
  auto n=restore_settings_file(runtime_.native(),native_path_);
  auto a=restore_adapter_selection(runtime_,adapter_path_);
  active_=true;return {n,a};
 }
 AdapterRuntime::StepReport step(std::vector<RotatingSphere>& b,ContactCache& c,Vec g,double dt){
  if(!active_)throw std::logic_error("not started");
  return runtime_.step_with_fallback(b,c,g,dt);
 }
 void stop(){
  if(!active_)throw std::logic_error("not started");
  save_settings_file(runtime_.native(),native_path_);
  save_adapter_selection(runtime_,adapter_path_);
  active_=false;
 }
};
}
