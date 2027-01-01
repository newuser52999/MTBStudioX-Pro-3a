#include "../Source/Core/hybrid_project_files.hpp"
#include "../Source/AppShell/autosave.hpp"
#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace fs=std::filesystem;
using namespace mtb::sim_make;
namespace detail=mtb::sim_make::project_file_detail;

static void require(bool ok){
 if(!ok)throw std::runtime_error("damaged history fixture failed");
}
static std::unique_ptr<HybridProjectSession> project(const std::string& name){
 auto session=std::make_unique<HybridProjectSession>();
 ProjectSetup setup;
 setup.project_name=name;
 setup.engine=EngineId::TransportTycoon;
 setup.physics=mtb::stage::PhysicsProvider::None;
 require(session->create(setup));
 return session;
}
// All revisions have the same name. Only a scene property changes.
static std::unique_ptr<HybridProjectSession> scene(unsigned revision){
 auto s=project("Cut");
 auto config=s->stage_config();
 config.camera_x=1000.f+static_cast<float>(revision);
 require(s->restore_stage_config(config));
 return s;
}
static bool matches(const fs::path& file,unsigned revision){
 auto s=std::make_unique<HybridProjectSession>();
 return load_project_file(file,*s)&&s->stage_config().camera_x==1000.f+revision;
}

enum class Fault{Empty,Truncated,Malformed,Retry,Full,Gap,Rollback,Healthy};
static bool scenario(const fs::path& file,bool automatic,unsigned count,unsigned bad,Fault kind){
 const auto target=automatic?mtb::app::autosave_path(file):file;
 auto slot=[&](unsigned i){return detail::suffixed_path(target,".bak"+std::to_string(i));};
 auto copy=[&](unsigned i){return detail::suffixed_path(slot(bad),".damaged."+std::to_string(i));};
 auto write=[](const fs::path& path,const std::string& bytes){
  std::ofstream out(path,std::ios::binary);
  out<<bytes;
  out.close();
  require(bool(out));
 };
 require(save_project_file(target,*scene(0),count));
 for(unsigned i=1;i<=count;++i)require(detail::write_verified_temp(slot(i),*scene(i)));
 if(kind==Fault::Empty)write(slot(bad),"");
 else if(kind==Fault::Truncated)fs::resize_file(slot(bad),fs::file_size(slot(bad))/2);
 else if(kind!=Fault::Healthy)write(slot(bad),std::string("partial\0write",13));
 auto original=detail::suffixed_path(file,".control");
 fs::copy_file(slot(bad),original);
 if(kind!=Fault::Healthy)require(!detail::readable_snapshot(original));
 if(kind==Fault::Full||kind==Fault::Retry)
  for(unsigned i=1;i<=detail::preserved_slots;++i)write(copy(i),"held"+std::to_string(i));
 if(kind==Fault::Gap)fs::copy_file(original,copy(4));
 auto intact=[&](){
  if(!matches(target,0)||!detail::identical_files(slot(bad),original))return false;
  for(unsigned i=1;i<=count;++i)if(i!=bad&&!matches(slot(i),i))return false;
  return true;
 };
 auto save=[&](){return save_project_file(target,*scene(30),count);};
 if(kind==Fault::Full||kind==Fault::Retry){
  if(save()||!intact())return false;
  for(unsigned i=1;i<=detail::preserved_slots;++i){
   std::ifstream in(copy(i));
   std::string held;
   if(!(in>>held)||held!="held"+std::to_string(i))return false;
  }
  if(kind==Fault::Full)return true;
  fs::remove(copy(6));
 }
 if(kind==Fault::Rollback){
  detail::BackupRotationTransaction tx{target,count};
  if(!tx.stage_and_rotate()||!tx.rollback()||!intact())return false;
 }
 if(!save()||!matches(target,30))return false;
 const unsigned stop=kind==Fault::Healthy?count:bad;
 for(unsigned i=1;i<=count;++i)if(!matches(slot(i),i<=stop?i-1:i))return false;
 if(kind==Fault::Healthy)return !fs::exists(copy(1));
 const unsigned archive=kind==Fault::Retry?6:kind==Fault::Gap?4:1;
 if(!detail::identical_files(copy(archive),original))return false;
 if(kind==Fault::Gap&&fs::exists(copy(1)))return false;
 if(kind==Fault::Rollback&&fs::exists(copy(2)))return false;
 // The core supports deeper histories than the shell picker exposes.
 // All slots were checked above. Also restore the oldest visible one.
 const auto visible=std::min(count,automatic?mtb::app::autosave_backups:mtb::app::project_backups);
 auto load=[&](const fs::path& p){return matches(p,visible<=stop?visible-1:visible);};
 const auto restored=automatic?mtb::app::recover_autosave(file,load):mtb::app::recover_project_backup(file,load);
 return !restored.empty()&&mtb::app::recovery_owner(restored)==file;
}
int main(){
 const auto root=fs::temp_directory_path()/("mtb_history_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 require(fs::create_directory(root));
 struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 unsigned total=0,failed=0;
 for(bool automatic:{false,true})for(unsigned count:{1u,2u,3u})
  for(unsigned bad=1;bad<=count;++bad)for(unsigned i=0;i<=static_cast<unsigned>(Fault::Healthy);++i){
   auto file=root/("case"+std::to_string(++total)+".mtbx");
   if(!scenario(file,automatic,count,bad,static_cast<Fault>(i))){
    std::cerr<<"FAIL kind="<<i<<" automatic="<<automatic<<" count="<<count<<" bad="<<bad<<'\n';
    ++failed;
   }
  }
 std::cout<<"V9 damaged history passed="<<total-failed<<" failed="<<failed<<" total="<<total<<'\n';
 return failed?1:0;
}
