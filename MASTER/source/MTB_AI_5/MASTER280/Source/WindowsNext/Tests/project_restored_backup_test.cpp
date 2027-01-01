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
 if(!ok)throw std::runtime_error("restored history fixture failed");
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

static bool scenario(fs::path file,unsigned count,unsigned restored,bool automatic,bool damaged,unsigned& restart){
 const auto path=automatic?mtb::app::autosave_path(file):file;
 auto slot=[&](const std::string& suffix){return detail::suffixed_path(path,suffix);};
 auto backup=[&](unsigned i){return slot(".bak"+std::to_string(i));};
 for(unsigned n=count+1;n>0;--n)require(save_project_file(path,*scene(n-1),count));
 for(unsigned i=1;i<=count;++i)require(matches(backup(i),i));
 if(restored){
  if(damaged)std::ofstream(path,std::ios::trunc)<<"incomplete";
  else require(fs::remove(path));
  auto s=std::make_unique<HybridProjectSession>();
  require(load_project_file(backup(restored),*s)&&save_project_file(path,*s,count));
  require(detail::identical_files(path,backup(restored)));
  if(damaged)require(fs::file_size(slot(".damaged.1"))==10);
  if(!automatic&&!damaged){
   detail::BackupRotationTransaction tx{};
   tx.target=path;tx.count=count;
   std::vector<detail::BackupMove> moves;
   require(tx.plan_moves(moves));
   // Abort after journal publication and after each individual rename.
   for(std::size_t n=0;n<=moves.size();++n){
    require(fs::copy_file(path,slot(".bak.tmp"))&&fs::copy_file(path,slot(".tmp")));
    require(detail::write_journal(slot(".bak.journal"),detail::JournalPhase::Rotating,moves));
    for(std::size_t i=0;i<n;++i)fs::rename(slot(moves[i].from_suffix),slot(moves[i].to_suffix));
    if(!recover_project_backups(path,count)||!recover_project_backups(path,count)||
       !matches(path,restored)||fs::exists(slot(".bak.journal"))||fs::exists(slot(".bak.evicting"))||
       fs::exists(slot(".bak.tmp"))||fs::exists(slot(".tmp")))return false;
    for(unsigned i=1;i<=count;++i)if(!matches(backup(i),i))return false;
    ++restart;
   }
  }
 }
 // The first edit after restoration promotes the restored snapshot.
 // Every other distinct backup must survive, in the same relative order.
 if(!save_project_file(path,*scene(99),count)||!matches(path,99)||!matches(backup(1),restored))return false;
 for(unsigned i=2;i<=count;++i){
  unsigned expected=restored&&i>restored?i:i-1;
  if(!matches(backup(i),expected))return false;
 }
 return !fs::exists(backup(count+1));
}
int main(){
 const auto root=fs::temp_directory_path()/("mtb_restore_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 require(fs::create_directory(root));
 struct Cleanup {fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 unsigned total=0,failed=0,restart=0;
 for(bool automatic:{false,true})for(unsigned count:{1u,2u,3u,4u,5u,20u}){
  for(unsigned restored=0;restored<=count;++restored)for(bool damaged:{false,true}){
   if(!restored&&damaged)continue;
   if(count==20&&restored>1&&restored!=10&&restored!=20)continue;
   auto file=root/("case"+std::to_string(++total)+".mtbx");
   if(!scenario(file,count,restored,automatic,damaged,restart)){
    ++failed;
    std::cerr<<"FAIL slots="<<count<<" restored="<<restored<<" auto="<<automatic<<" damaged="<<damaged<<'\n';
   }
  }
 }
 std::cout<<"V9 restored history passed="<<total-failed<<" failed="<<failed<<" restarts="<<restart<<'\n';
 return failed?1:0;
}
