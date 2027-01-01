#pragma once
#include "clone_importer.hpp"
#include <map>
#include <set>
#include <deque>
namespace mtb::clone {
struct DependencyResult {
 std::set<fs::path> assets, missing;
 bool complete() const { return missing.empty(); }
};
class DependencyGraph {
 std::map<fs::path,std::set<fs::path>> edges_;
 static bool valid(const fs::path& p) {
  if(p.empty() || p.has_root_path() || p==".") return false;
  for(const auto& part:p) if(part==".." || part==".") return false;
  return true;
 }
public:
 bool add_asset(const ImportEntry& entry) {
  return valid(entry.relative) && edges_.try_emplace(entry.relative).second;
 }
 bool add_dependency(const fs::path& asset,const fs::path& dependency) {
  auto it=edges_.find(asset);
  if(it==edges_.end() || !valid(dependency)) return false;
  return it->second.insert(dependency).second;
 }
 DependencyResult resolve(const std::vector<fs::path>& selection) const {
  DependencyResult out;
  std::deque<fs::path> pending(selection.begin(),selection.end());
  while(!pending.empty()) {
   auto p=std::move(pending.front()); pending.pop_front();
   auto it=edges_.find(p);
   if(it==edges_.end()) {out.missing.insert(p); continue;}
   if(!out.assets.insert(p).second) continue;
   for(const auto& dep:it->second) pending.push_back(dep);
  }
  return out;
 }
};
}
