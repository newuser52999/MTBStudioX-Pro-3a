#pragma once
#include <mtb/asset_favourites.hpp>
#include <utility>
namespace mtb {
class AssetCatalogue {
 std::vector<AssetRecord> records_;
 AssetTags tags_;
 AssetFavourites favourites_;
public:
 bool contains(const std::string& id) const { return std::any_of(records_.begin(),records_.end(),[&](const auto& a){return a.id==id;}); }
 bool add(AssetRecord a) { if(a.id.empty()||a.name.empty()||a.type.empty()||contains(a.id)) return false; records_.push_back(std::move(a)); return true; }
 bool remove(const std::string& id) { auto i=std::find_if(records_.begin(),records_.end(),[&](const auto& a){return a.id==id;}); if(i==records_.end()) return false; tags_.erase_asset(id); favourites_.remove(id); records_.erase(i); return true; }
 bool tag(const std::string& id,std::string_view t) { return contains(id)&&tags_.add(id,t); }
 bool untag(const std::string& id,std::string_view t) { return tags_.remove(id,t); }
 bool favourite(const std::string& id,bool enabled) { return contains(id)&&(enabled?favourites_.add(id):favourites_.remove(id)); }
 std::vector<AssetRecord> search(const std::string& q={},const std::string& type={},const std::vector<std::string>& tags={},bool only_favourites=false) const { return only_favourites?search_favourites(records_,tags_,favourites_,q,type,tags):search_assets(records_,tags_,q,type,tags); }
};
}
