#pragma once
#include "adapter.hpp"
#include <string_view>
#include "persistence.hpp"
namespace mtbx::core {
// Explicit startup/shutdown hooks; native configuration remains independently persisted.
inline void save_adapter_selection(const AdapterRuntime& r,const fs::path& p){
 const auto& name=r.selected(); if(name.size()>4000)throw std::invalid_argument("adapter name too long");
 auto tmp=settings_suffix(p,".tmp"); if(fs::exists(tmp))throw std::runtime_error("stale temporary file");
 try {std::ofstream f(tmp,std::ios::binary|std::ios::trunc);f.exceptions(std::ios::failbit|std::ios::badbit);f<<"MTBX-ADAPTER1\n"<<name;f.close();fs::rename(tmp,p);}
 catch(...){std::error_code ec;fs::remove(tmp,ec);throw;}
}
enum class AdapterStartup { Native, External, Recovered };
inline AdapterStartup restore_adapter_selection(AdapterRuntime& r,const fs::path& p){
 r.select("");
 try {auto data=read_settings_file(p);constexpr std::string_view prefix="MTBX-ADAPTER1\n";
 if(!data.starts_with(prefix)||data.size()-prefix.size()>4000)return AdapterStartup::Recovered;
 auto name=data.substr(prefix.size());r.select(name);return name.empty()?AdapterStartup::Native:AdapterStartup::External;
 }catch(const std::bad_alloc&){throw;}catch(const std::exception&){return AdapterStartup::Recovered;}
}
}
