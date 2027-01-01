#pragma once
#include <map>
#include <set>
#include <string>
#include <string_view>
namespace mtb {
class AssetTags {
 std::map<std::string,std::set<std::string>> tags_;
 static std::string normalize(std::string_view s) {
  auto a=s.find_first_not_of(" \t"); if(a==s.npos) return {};
  s=s.substr(a,s.find_last_not_of(" \t")-a+1);
  if(s.size()>64) return {};
  std::string r; for(unsigned char c:s) { if(c<32 || c==127) return {}; r+=static_cast<char>(c>='A'&&c<='Z'?c+32:c); } return r;
 }
public:
 bool add(const std::string& id,std::string_view tag) { auto t=normalize(tag); if(id.empty()||t.empty()) return false; return tags_[id].insert(t).second; }
 bool remove(const std::string& id,std::string_view tag) { auto i=tags_.find(id); if(i==tags_.end()) return false; bool removed=i->second.erase(normalize(tag))!=0; if(i->second.empty()) tags_.erase(i); return removed; }
 bool contains(const std::string& id,std::string_view tag) const { auto i=tags_.find(id); return i!=tags_.end() && i->second.count(normalize(tag))!=0; }
 std::set<std::string> list(const std::string& id) const { auto i=tags_.find(id); return i==tags_.end()?std::set<std::string>{}:i->second; }
 void erase_asset(const std::string& id) { tags_.erase(id); }
};
}
