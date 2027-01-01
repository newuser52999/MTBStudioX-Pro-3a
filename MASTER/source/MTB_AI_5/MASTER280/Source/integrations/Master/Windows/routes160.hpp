// © 2026 MTBSTUDIOX. Shared by the Win32 menu and both entry adapters.
#pragma once
namespace mtb160 {
inline constexpr unsigned first=48200, copy_id=first+27;
inline constexpr const char* keys[]={"character","shape","text3d","stage","asset","video","movie","music","all"};
inline constexpr const wchar_t* labels[]={L"Character",L"Shape",L"Text 3D",L"Stage",L"Asset",L"Video",L"Movie",L"Music",L"All eight engines"};
inline constexpr const char* modes[]={"native","ai","hybrid"};
inline constexpr const wchar_t* captions[]={L"Local Native",L"Local AI",L"Hybrid"};
inline constexpr unsigned review_id=48300;
inline constexpr bool preview(unsigned id){return id>=review_id&&id<review_id+4;}
inline constexpr unsigned pack_id=48400, restore_id=48401, asset_id=48402;
inline constexpr bool transfer(unsigned id){return id>=pack_id&&id<pack_id+30;}
inline constexpr bool package_menu(unsigned id){return id>=pack_id&&id<pack_id+10;}
inline constexpr bool valid(unsigned id){return id>=first && id<=copy_id;}
template<typename C> inline unsigned parse(const C* s){
 unsigned id=0;
 for(unsigned i=0;i<5;++i){
  if(s[i]<'0'||s[i]>'9')return 0;
  id=id*10+static_cast<unsigned>(s[i]-'0');
 }
 return s[5]||(!valid(id)&&!preview(id)&&!transfer(id))?0:id;
}
struct Request{const char *mode,*route;};
inline constexpr Request decode(unsigned id){
 if(transfer(id)){
  constexpr const char* device[]={"deliver-auto","deliver-radeon","deliver-cpu"};
  auto pos=(id-pack_id)%10;
  return {device[(id-pack_id)/10],pos==0?"editable":pos==1?"restore":keys[pos-2]};
 }
 if(preview(id)){
  constexpr const char* tasks[]={"window","radeon","auto","cpu"};
  return {"preview",tasks[id-review_id]};
 }
 if(!valid(id))return {nullptr,nullptr};
 if(id==copy_id)return {"copy","save"};
 return {modes[(id-first)/9],keys[(id-first)%9]};
}
}
