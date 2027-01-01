#pragma once
#include "lifecycle.hpp"
namespace mtbx::core {
struct UnifiedSettings { BackendSettings native; std::string adapter; };
inline UnifiedSettings decode_unified(const std::string& data){
 const std::string prefix="MTBX-UNIFIED1\n";
 if(!data.starts_with(prefix))throw std::invalid_argument("header");
 auto end=data.find('\n',prefix.size());
 if(end==std::string::npos)throw std::invalid_argument("separator");
 return {decode_settings(data.substr(prefix.size(),end-prefix.size())),data.substr(end+1)};
}
inline void save_unified(AdapterRuntime& r,const fs::path& p){
 auto data=std::string("MTBX-UNIFIED1\n")+r.native().save()+"\n"+r.selected();
 if(data.size()>4096)throw std::invalid_argument("settings size");
 auto tmp=settings_suffix(p,".tmp"),bak=settings_suffix(p,".bak"),bt=settings_suffix(p,".bak.tmp");
 if(fs::exists(tmp)||fs::exists(bt))throw std::runtime_error("stale temporary file");
 try {
  std::ofstream f(tmp,std::ios::binary);f.exceptions(std::ios::failbit|std::ios::badbit);f<<data;f.close();
  bool valid=false;try{decode_unified(read_settings_file(p));valid=true;}catch(const std::bad_alloc&){throw;}catch(const std::exception&){}
  if(valid){fs::copy_file(p,bt);fs::rename(bt,bak);}
  fs::rename(tmp,p);
 }catch(...){std::error_code ec;fs::remove(tmp,ec);fs::remove(bt,ec);throw;}
}
class UnifiedLifecycle {
 AdapterRuntime runtime_;fs::path path_;bool active_=false;
public:
 explicit UnifiedLifecycle(fs::path p):path_(std::move(p)){if(path_.empty())throw std::invalid_argument("path");}
 AdapterRuntime& runtime() noexcept{return runtime_;}
 bool active() const noexcept{return active_;}
 Lifecycle::Startup start(){
  if(active_)throw std::logic_error("already started");
  for(auto origin:{SettingsOrigin::Primary,SettingsOrigin::Backup}){
   UnifiedSettings s;try{s=decode_unified(read_settings_file(origin==SettingsOrigin::Primary?path_:settings_suffix(path_,".bak")));}catch(const std::bad_alloc&){throw;}catch(const std::exception&){continue;}
   auto a=AdapterStartup::Native;try{runtime_.select(s.adapter);if(!s.adapter.empty())a=AdapterStartup::External;}catch(const std::invalid_argument&){runtime_.select("");a=AdapterStartup::Recovered;}
   runtime_.native().configure(s.native);active_=true;return {origin,a};
  }
  runtime_.select("");active_=true;return {SettingsOrigin::Unchanged,AdapterStartup::Recovered};
 }
 // Prefer unified primary/backup; migrate only if neither is readable.
 Lifecycle::Startup start_migrating(const fs::path& native,const fs::path& adapter){
  if(active_)throw std::logic_error("already started");
  if(native.empty()||adapter.empty())throw std::invalid_argument("legacy paths");
  for(const auto& p:{native,adapter})for(const auto& q:{path_,settings_suffix(path_,".bak"),settings_suffix(path_,".tmp"),settings_suffix(path_,".bak.tmp")})
   if(fs::absolute(p).lexically_normal()==fs::absolute(q).lexically_normal())throw std::invalid_argument("overlapping paths");
  auto result=start();
  if(result.native!=SettingsOrigin::Unchanged)return result;
  active_=false;
  auto previous=runtime_.native().settings();
  auto selected=runtime_.selected();
  try {
   result.native=restore_settings_file(runtime_.native(),native);
   result.adapter=restore_adapter_selection(runtime_,adapter);
   if(result.native!=SettingsOrigin::Unchanged||result.adapter!=AdapterStartup::Recovered)save_unified(runtime_,path_);
   active_=true;return result;
  }catch(...){runtime_.native().configure(previous);runtime_.select(selected);throw;}
 }
 void stop(){if(!active_)throw std::logic_error("not started");save_unified(runtime_,path_);active_=false;}
 AdapterRuntime::StepReport step(std::vector<RotatingSphere>& b,ContactCache& c,Vec g,double dt){if(!active_)throw std::logic_error("not started");return runtime_.step_with_fallback(b,c,g,dt);}
};
}
