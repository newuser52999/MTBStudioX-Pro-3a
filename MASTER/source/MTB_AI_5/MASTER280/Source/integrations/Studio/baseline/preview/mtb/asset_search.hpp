#pragma once
#include <mtb/asset_tags.hpp>
#include <vector>
#include <algorithm>
namespace mtb {
struct AssetRecord { std::string id, name, type; };
inline std::string search_fold(std::string s) { for(auto& c:s) if(c>='A'&&c<='Z') c=static_cast<char>(c+32); return s; }
inline std::vector<AssetRecord> search_assets(const std::vector<AssetRecord>& assets,const AssetTags& tags,const std::string& query,const std::string& type,const std::vector<std::string>& required) {
 std::vector<AssetRecord> result;
 const auto q=search_fold(query), t=search_fold(type);
 for(const auto& a:assets) {
  if(a.id.empty() || (!t.empty() && search_fold(a.type)!=t)) continue;
  if(search_fold(a.name).find(q)==std::string::npos && search_fold(a.id).find(q)==std::string::npos) continue;
  if(!std::all_of(required.begin(),required.end(),[&](const auto& tag){return tags.contains(a.id,tag);})) continue;
  result.push_back(a);
 }
 return result;
}
}
