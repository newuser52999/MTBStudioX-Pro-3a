#pragma once
#include "clone_queue.hpp"
#include <fstream>
#include <iomanip>
#include <sstream>
namespace mtb::clone {
enum class JobState { queued, running, paused, complete, failed };
struct Job { fs::path relative; JobState state=JobState::queued; };
class JobQueue {
 std::map<fs::path,Job> jobs_;
 static bool valid(const fs::path& p) {
  if(p.empty()||p.has_root_path()||p.generic_string().find_first_of("\r\n\\:")!=std::string::npos) return false;
  for(const auto& part:p) if(part==".."||part=="."||part.empty()) return false;
  return true;
 }
public:
 const auto& jobs() const noexcept {return jobs_;}
 bool enqueue(const QueueItem& item) {return jobs_.size()<10000&&valid(item.relative)&&jobs_.emplace(item.relative,Job{item.relative}).second;}
 bool transition(const fs::path& p,JobState next) {
  auto it=jobs_.find(p); if(it==jobs_.end()) return false;
  auto old=it->second.state;
  if(!((old==JobState::queued&&next==JobState::running)||(old==JobState::running&&(next==JobState::paused||next==JobState::complete||next==JobState::failed))||(old==JobState::paused&&next==JobState::queued))) return false;
  it->second.state=next; return true;
 }
 // Caller supplies a trusted, separate verification directory and a fresh snapshot path.
 bool save(const fs::path& path) const {
  std::error_code ec; auto status=fs::symlink_status(path,ec); if(status.type()!=fs::file_type::not_found) return false;
  std::ofstream out(path,std::ios::binary); if(!out) return false;
  out<<"MTB-JOBS-1\n"<<jobs_.size()<<'\n';
  for(const auto& [p,j]:jobs_) out<<static_cast<int>(j.state)<<' '<<std::quoted(p.generic_string())<<'\n';
  out.close(); return bool(out);
 }
 bool load(const fs::path& path) {
  std::error_code ec; auto size=fs::file_size(path,ec); if(ec||size>8U*1024U*1024U) return false;
  std::ifstream in(path,std::ios::binary); std::string magic; std::size_t count=0;
  if(!std::getline(in,magic)||magic!="MTB-JOBS-1"||!(in>>count)||count>10000) return false;
  std::map<fs::path,Job> candidate;
  for(std::size_t i=0;i<count;++i){int state=-1; std::string name; if(!(in>>state>>std::quoted(name))||state<0||state>4) return false;
   fs::path p(name); if(!valid(p)) return false;
   auto s=static_cast<JobState>(state); if(s==JobState::running) s=JobState::paused;
   if(!candidate.emplace(p,Job{p,s}).second) return false;
  }
  in>>std::ws; if(!in.eof()) return false;
  jobs_.swap(candidate); return true;
 }
};
}
