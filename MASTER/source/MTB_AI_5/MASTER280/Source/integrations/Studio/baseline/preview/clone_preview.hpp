#pragma once
#include "asset_browser.hpp"
namespace mtb {
// Registers a new design request only; never copies source content or metadata.
inline bool register_clone_preview(AssetBrowser& browser,bool open,const std::string& first,const std::string& second,const std::string& name){
 if(!open || first.empty() || first==second || name.size()>128 || name.find_first_not_of(" \t\r\n")==std::string::npos)return false;
 bool a=false,b=second.empty();
 for(const auto& r:browser.search("")){a=a||r.id==first;b=b||r.id==second;}
 if(!a||!b)return false;
 return browser.add({"clone-request:"+name,name,second.empty()?"clone-preview":"fusion-preview"});
}
}
