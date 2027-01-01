#pragma once
#include "runtime.hpp"
#include <filesystem>
#include <fstream>
namespace mtbx::core {
namespace fs = std::filesystem;
inline std::string read_settings_file(const fs::path& p){
 std::ifstream f(p,std::ios::binary); if(!f) throw std::runtime_error("open settings");
 char buf[4097]; f.read(buf,sizeof buf); if(f.bad()||f.gcount()>4096) throw std::runtime_error("settings size");
 return std::string(buf,static_cast<std::size_t>(f.gcount()));
}
inline fs::path settings_suffix(fs::path p,const char* suffix){p+=suffix;return p;}
inline void save_settings_file(const Runtime& r,const fs::path& p){
 auto tmp=settings_suffix(p,".tmp"), bak=settings_suffix(p,".bak");
 if(fs::exists(tmp)) throw std::runtime_error("stale temporary file");
 auto data=r.save();
 try {
  std::ofstream f(tmp,std::ios::binary|std::ios::trunc); f.exceptions(std::ios::failbit|std::ios::badbit); f<<data; f.close();
  if(fs::exists(p)) { bool valid=false; try {decode_settings(read_settings_file(p));valid=true;} catch(const std::exception&) {} if(valid) fs::copy_file(p,bak,fs::copy_options::overwrite_existing); }
  fs::rename(tmp,p);
 } catch(...) {std::error_code ec;fs::remove(tmp,ec);throw;}
}
enum class SettingsOrigin { Primary, Backup, Unchanged };
inline SettingsOrigin restore_settings_file(Runtime& r,const fs::path& p){
 try {r.load(read_settings_file(p));return SettingsOrigin::Primary;} catch(const std::exception&) {}
 try {r.load(read_settings_file(settings_suffix(p,".bak")));return SettingsOrigin::Backup;} catch(const std::exception&) {}
 return SettingsOrigin::Unchanged;
}
}
