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
 if(!ok)throw std::runtime_error("sparse backup fixture failed");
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
static bool named(const fs::path& path,const std::string& name){
 auto session=std::make_unique<HybridProjectSession>();
 return load_project_file(path,*session)&&session->setup().project_name==name;
}

static bool scenario(const fs::path& file,unsigned count,unsigned mask,bool autosave,unsigned& restarts){
 const auto target=autosave?mtb::app::autosave_path(file):file;
 auto slot=[&](const std::string& suffix){return detail::suffixed_path(target,suffix);};
 auto backup=[&](unsigned n){return slot(".bak"+std::to_string(n));};
 auto present=[&](unsigned n){return (mask&(1u<<(n-1)))!=0;};
 auto name=[](unsigned n){return "checkpoint"+std::to_string(n);};
 require(save_project_file(target,*project("current"),count));
 for(unsigned i=1;i<=count;++i)
  if(present(i))require(save_project_file(backup(i),*project(name(i)),0));

 // Replay every interruption of a rotation with a hole and older files.
 unsigned gap=1;
 while(gap<=count&&present(gap))++gap;
 if(gap<count&&present(count)){
  detail::BackupRotationTransaction tx{};
  tx.target=target;tx.count=count;
  std::vector<detail::BackupMove> moves;
  require(tx.plan_moves(moves));
  for(std::size_t completed=0;completed<=moves.size();++completed){
   require(fs::copy_file(target,slot(".bak.tmp"))&&fs::copy_file(target,slot(".tmp")));
   require(detail::write_journal(slot(".bak.journal"),detail::JournalPhase::Rotating,moves));
   for(std::size_t i=0;i<completed;++i)
    fs::rename(slot(moves[i].from_suffix),slot(moves[i].to_suffix));
   if(!recover_project_backups(target,count)||!recover_project_backups(target,count)||
      !named(target,"current")||fs::exists(slot(".bak.journal"))||fs::exists(slot(".bak.evicting"))||
      fs::exists(slot(".bak.tmp"))||fs::exists(slot(".tmp")))return false;
   for(unsigned i=1;i<=count;++i)
    if(present(i)?!named(backup(i),name(i)):fs::exists(backup(i)))return false;
   ++restarts;
  }
 }
 if(!save_project_file(target,*project("next"),count)||!named(target,"next")||
    !named(backup(1),"current")||fs::exists(backup(count+1)))return false;
 // Only the prefix before the first hole needs to move. Reload every
 // surviving snapshot, including the oldest after a manual recovery.
 for(unsigned i=2;i<=count;++i){
  const auto source=i<=gap?i-1:i;
  if(present(source)?!named(backup(i),name(source)):fs::exists(backup(i)))return false;
 }
 return true;
}
int main(){
 const auto root=fs::temp_directory_path()/("mtb_sparse_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 require(fs::create_directory(root));
 struct Cleanup {fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 unsigned total=0,failed=0,restarts=0;
 for(bool autosave:{false,true}){
  auto run=[&](unsigned count,unsigned mask){
   const auto file=root/("session"+std::to_string(++total)+".mtbx");
   if(!scenario(file,count,mask,autosave,restarts)){
    ++failed;
    std::cerr<<"FAIL count="<<count<<" mask="<<mask<<" autosave="<<autosave<<'\n';
   }
  };
  for(unsigned count=1;count<=5;++count)
   for(unsigned mask=0;mask<(1u<<count);++mask)run(count,mask);
  for(unsigned hole:{0u,9u,18u})run(20,((1u<<20)-1)^(1u<<hole));
 }
 std::cout<<"V9 sparse rotations passed="<<total-failed<<" failed="<<failed<<" restart checks="<<restarts<<'\n';
 return failed?1:0;
}
