#include "../Source/Core/hybrid_project_files.hpp"
#include "../Source/Core/utf8_path.hpp"
#include <chrono>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>

namespace {
using namespace mtb::sim_make;
namespace fs=std::filesystem;
void require(bool ok){
 if(!ok)throw std::runtime_error("storage collision fixture");
}
std::unique_ptr<HybridProjectSession> scene(){
 auto s=std::make_unique<HybridProjectSession>();
 ProjectSetup setup;
 setup.project_name="Film";
 setup.engine=EngineId::TransportTycoon;
 setup.physics=mtb::stage::PhysicsProvider::None;
 require(s->create(setup));
 return s;
}
void write(const fs::path& p){
 fs::create_directories(p.parent_path());
 std::ofstream out(p,std::ios::binary);
 out<<"imported source";
 out.close();
 require(bool(out));
}
using Snapshot=std::map<fs::path,std::pair<fs::perms,std::string>>;
Snapshot snapshot(const fs::path& dir){
 Snapshot result;
 for(const auto& entry:fs::recursive_directory_iterator(dir)){
  const auto& p=entry.path();
  const auto st=entry.symlink_status();
  auto& value=result[p];
  value.first=st.permissions();
  if(fs::is_symlink(st))value.second="link:"+mtb::path_utf8(fs::read_symlink(p));
  else if(fs::is_regular_file(st)){
   std::ifstream in(p,std::ios::binary);
   require(bool(in));
   value.second.assign(std::istreambuf_iterator<char>(in),{});
  }
 }
 return result;
}
bool catalog(const fs::path& dir,const std::string& name,const std::string& asset,
             unsigned depth,bool reject){
 const auto file=dir/mtb::utf8_path(name);
 const auto media=dir/mtb::utf8_path(asset);
 auto s=scene();
 require(save_project_file(file,*s,depth));
 require(s->add_asset({7,s->setup().engine,AssetKind::Background,"Image",asset,"",AssetState::Imported}));
 write(media);
 const auto old=snapshot(dir);
 const auto root=s->media_timeline().audio_root();
 const bool saved=save_project_file(file,*s,depth);
 if(reject)return !saved&&snapshot(dir)==old&&root==s->media_timeline().audio_root();
 auto opened=std::make_unique<HybridProjectSession>();
 return saved&&load_project_file(file,*opened)&&opened->assets().find(7)&&
        snapshot(dir).at(media)==old.at(media);
}
bool nested(const fs::path& dir,const std::string& suffix,bool reject){
 auto s=scene();
 const auto media=dir/"Assets"/("film.mtbx"+suffix);
 const auto file=dir/(reject?"Assets":"Other")/"film.mtbx";
 write(media);
 require(s->add_asset({5,s->setup().engine,AssetKind::Image,"Plate",
        "Assets/film.mtbx"+suffix,"",AssetState::Imported}));
 require(save_project_file(dir/"work.mtbx",*s));
 const auto before=snapshot(dir);
 const bool saved=save_project_file(file,*s);
 if(reject)return !saved&&before==snapshot(dir)&&s->media_timeline().audio_root()==dir;
 return saved&&snapshot(dir).at(media)==before.at(media);
}
bool alias(const fs::path& dir,const std::string& suffix,unsigned kind){
 const auto file=dir/"film.mtbx";
 const auto side=dir/("film.mtbx"+suffix);
 const auto media=dir/"original.png";
 auto s=scene();
 require(save_project_file(file,*s));
 auto stage=s->stage_config();
 stage.camera_x+=11;
 require(s->restore_stage_config(stage));
 if(kind){
  write(media);
  fs::permissions(media,fs::perms::owner_read);
 }
 if(kind==2)fs::create_hard_link(media,side);
 else fs::create_symlink(media.filename(),side);
 const auto old=snapshot(dir);
 const bool saved=save_project_file(file,*s);
 const bool ok=!saved&&old==snapshot(dir);
 if(kind)fs::permissions(media,fs::perms::owner_write,fs::perm_options::add);
 return ok;
}
}
int main(){
 const auto root=fs::temp_directory_path()/("mtb-collision-"+std::to_string(
   std::chrono::steady_clock::now().time_since_epoch().count()));
 require(fs::create_directory(root));
 struct Cleanup{fs::path dir;~Cleanup(){std::error_code ec;fs::remove_all(dir,ec);}} cleanup{root};
 unsigned total=0,failed=0;
 auto next=[&](){return root/std::to_string(++total);};
 auto check=[&](bool ok,const std::string& what){
  if(!ok){++failed;std::cout<<"FAIL "<<what<<'\n';}
 };
 for(const std::string name:{"still.png","cut.autosave.mtbx","sc\xc3\xa8ne.mtbx"}){
  for(unsigned depth:{0u,1u,3u}){
   for(const std::string suffix:{"",".tmp",".bak.tmp",".bak.evicting"})
    check(catalog(next(),name,name+suffix,depth,true),"reserved "+name+suffix);
   if(depth){
    for(const std::string suffix:{".bak1",".bak.journal.tmp"})
     check(catalog(next(),name,name+suffix,depth,true),"rotation "+name+suffix);
   }
   for(const std::string& asset:{"Assets/"+name,name+".bak21",name+".tmp.png",name+"2"})
    check(catalog(next(),name,asset,depth,false),"distinct "+asset);
  }
 }
 for(const std::string suffix:{"",".tmp",".bak1",".bak.tmp"})
  for(bool reject:{false,true})check(nested(next(),suffix,reject),"nested "+suffix+" "+std::to_string(reject));
 std::cout<<"catalog="<<total-failed<<"/"<<total<<'\n';
 std::error_code ec;
 fs::create_symlink("missing",root/"link",ec);
 const bool links=!ec;
 if(links){
  for(const std::string suffix:{".tmp",".bak.tmp",".bak.evicting",".bak.journal.tmp",".bak1"})
   for(unsigned kind:{0u,1u})check(alias(next(),suffix,kind),"symlink "+suffix+" "+std::to_string(kind));
 }
 write(root/"source");
 fs::create_hard_link(root/"source",root/"second",ec);
 const bool hard=!ec;
#ifndef _WIN32
 if(hard)for(const std::string suffix:{".tmp",".bak.tmp",".bak.journal.tmp"})
  check(alias(next(),suffix,2),"hardlink "+suffix);
#endif
 std::cout<<"total="<<total-failed<<"/"<<total<<" symlinks="<<links<<" hardlinks="<<hard<<'\n';
 return failed?1:0;
}
