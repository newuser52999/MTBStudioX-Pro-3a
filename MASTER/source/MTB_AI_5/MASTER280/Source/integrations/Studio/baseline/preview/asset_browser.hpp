#pragma once
#include <mtb/asset_catalogue.hpp>
namespace mtb {
class AssetBrowser {
 AssetCatalogue catalogue_;
public:
 bool add(AssetRecord a){return catalogue_.add(std::move(a));}
 bool tag(const std::string& id,const std::string& t){return catalogue_.tag(id,t);}
 bool favourite(const std::string& id,bool on){return catalogue_.favourite(id,on);}
 auto search(const std::string& q,bool favourites=false) const {return catalogue_.search(q,{}, {},favourites);}
 void clear(){catalogue_=AssetCatalogue{};}
};
}
