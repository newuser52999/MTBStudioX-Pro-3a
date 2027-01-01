#pragma once
#include <mtb/asset_search.hpp>
#include <set>
namespace mtb {
class AssetFavourites {
 std::set<std::string> ids_;
public:
 bool add(const std::string& id) { return !id.empty() && ids_.insert(id).second; }
 bool remove(const std::string& id) { return ids_.erase(id)!=0; }
 bool contains(const std::string& id) const { return ids_.count(id)!=0; }
 const std::set<std::string>& list() const { return ids_; }
};
inline std::vector<AssetRecord> search_favourites(const std::vector<AssetRecord>& assets,const AssetTags& tags,const AssetFavourites& favourites,const std::string& query,const std::string& type,const std::vector<std::string>& required) {
 auto result=search_assets(assets,tags,query,type,required);
 result.erase(std::remove_if(result.begin(),result.end(),[&](const auto& a){return !favourites.contains(a.id);}),result.end());
 return result;
}
}
