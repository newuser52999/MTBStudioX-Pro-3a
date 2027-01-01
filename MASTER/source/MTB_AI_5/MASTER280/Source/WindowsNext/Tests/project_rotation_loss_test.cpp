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
 if(!ok)throw std::runtime_error("rotation loss fixture failed");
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

// Lose only the unpublished temp, as can happen when a cleanup tool
// runs before reopening the project. The journal and old files remain.
static bool trial(const fs::path& file,bool automatic,unsigned depth,unsigned steps,
                  bool sparse,bool published){
 const auto base=automatic?mtb::app::autosave_path(file):file;
 auto at=[&](const std::string& suffix){return detail::suffixed_path(base,suffix);};
 auto backup=[&](unsigned i){return at(".bak"+std::to_string(i));};
 const auto journal=at(".bak.journal");
 for(unsigned i=depth+1;i;--i)require(save_project_file(base,*scene(i-1),depth));
 if(sparse)require(fs::remove(backup(depth-1)));
 detail::BackupRotationTransaction tx{base,depth};
 std::vector<detail::BackupMove> plan;
 require(tx.plan_moves(plan)&&steps<=plan.size());
 require(detail::write_verified_temp(at(".tmp"),*scene(90)));
 require(fs::copy_file(base,at(".bak.tmp")));
 require(detail::write_journal(journal,detail::JournalPhase::Rotating,plan));
 for(unsigned i=0;i<steps;++i)fs::rename(at(plan[i].from_suffix),at(plan[i].to_suffix));
 if(published)require(steps==plan.size()&&detail::replace_file(at(".tmp"),base));
 else require(fs::remove(at(".tmp")));
 if(!recover_project_backups(base,depth)||!recover_project_backups(base,depth)||
    fs::exists(journal)||fs::exists(at(".bak.evicting"))||fs::exists(at(".bak.tmp"))||
    !matches(base,published?90:0))return false;
 for(unsigned i=1;i<=depth;++i){
  if(sparse&&i==depth-1&&!published){if(fs::exists(backup(i)))return false;}
  else if(!matches(backup(i),published&&(!sparse||i<depth)?i-1:i))return false;
 }
 if(!save_project_file(base,*scene(99),depth)||!matches(base,99))return false;
 return matches(backup(1),published?90:0);
}
int main(){
 const auto root=fs::temp_directory_path()/("mtb_rotation_loss_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 require(fs::create_directory(root));
 struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 unsigned total=0,failed=0;
 for(bool automatic:{false,true})for(unsigned depth:{1u,2u,3u,5u,20u})for(bool sparse:{false,true}){
  if(sparse&&depth<2)continue;
  const unsigned moves=sparse?depth-1:depth+1;
  for(unsigned i=0;i<=moves+1;++i){
   const bool publish=i>moves;
   if(!trial(root/(std::to_string(++total)+".mtbx"),automatic,depth,publish?moves:i,sparse,publish)){
    ++failed;
    std::cout<<"FAIL auto="<<automatic<<" depth="<<depth<<" sparse="<<sparse<<" step="<<i<<" published="<<publish<<'\n';
   }
  }
 }
 std::cout<<"rotation passed="<<total-failed<<" failed="<<failed<<" total="<<total<<'\n';
 return failed?1:0;
}
