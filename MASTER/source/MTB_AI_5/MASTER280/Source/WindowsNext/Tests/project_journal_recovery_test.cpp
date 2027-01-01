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
 if(!ok)throw std::runtime_error("journal fixture failed");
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

enum class Payload { Unique,Duplicate,Partial,Full,Existing };
static bool scenario(const fs::path& file,bool automatic,bool pending,unsigned steps,Payload payload){
 const auto base=automatic?mtb::app::autosave_path(file):file;
 auto slot=[&](const std::string& suffix){return detail::suffixed_path(base,suffix);};
 for(int i=1;i<=4;++i)require(save_project_file(base,*project("old"+std::to_string(i)),3));
 const auto temp=slot(".tmp"),journal=slot(".bak.journal");
 const auto copy=detail::interrupted_path(temp,1);
 // A new save has been completely flushed before rotation starts.
 if(payload==Payload::Partial)std::ofstream(temp)<<"MTBHYBRID 9";
 else if(payload==Payload::Duplicate)require(fs::copy_file(base,temp));
 else require(detail::write_verified_temp(temp,*project("unpublished")));
 if(payload==Payload::Existing)require(fs::copy_file(temp,copy));
 if(payload==Payload::Full)
  for(unsigned i=1;i<=detail::preserved_slots;++i)
   require(fs::copy_file(base,detail::interrupted_path(temp,i)));
 detail::BackupRotationTransaction tx{base,3};
 std::vector<detail::BackupMove> plan;
 require(tx.plan_moves(plan)&&plan.size()==4);
 require(fs::copy_file(base,slot(".bak.tmp")));
 for(unsigned i=0;i<steps;++i)fs::rename(slot(plan[i].from_suffix),slot(plan[i].to_suffix));
 if(pending)plan.resize(steps);
 require(detail::write_journal(journal,pending?detail::JournalPhase::RollbackPending:
                               detail::JournalPhase::Rotating,plan));
 if(payload==Payload::Full){
  if(recover_project_backups(base)||!named(temp,"unpublished")||!fs::exists(journal)||
     !named(slot(".bak.evicting"),"old1")||!named(slot(".bak1"),"old4"))return false;
  for(unsigned i=1;i<=detail::preserved_slots;++i)
   if(!named(detail::interrupted_path(temp,i),"old4"))return false;
  fs::remove(copy);
 }
 if(!recover_project_backups(base)||!recover_project_backups(base)||fs::exists(temp)||
    fs::exists(journal)||fs::exists(slot(".bak.tmp"))||fs::exists(slot(".bak.evicting"))||
    !named(base,"old4")||!named(slot(".bak1"),"old3")||
    !named(slot(".bak2"),"old2")||!named(slot(".bak3"),"old1"))return false;
 if(payload==Payload::Duplicate||payload==Payload::Partial)return !fs::exists(copy);
 const auto second=detail::interrupted_path(temp,2);
 if(!named(copy,"unpublished")||(payload==Payload::Full?!named(second,"old4"):fs::exists(second))||
    mtb::app::recovery_owner(copy)!=file)return false;
 // Recover through the existing dialog path after the next normal save.
 if(!save_project_file(base,*project("next"))||!named(base,"next"))return false;
 auto load=[](const fs::path& path){return named(path,"unpublished");};
 return (automatic?mtb::app::recover_autosave(file,load):mtb::app::recover_project_backup(file,load))==copy;
}

int main(){
 const auto root=fs::temp_directory_path()/("mtb_journal_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 require(fs::create_directory(root));
 struct Cleanup {fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 int total=0,fail=0;
 for(bool automatic:{false,true})for(bool pending:{false,true})
  for(auto payload:{Payload::Unique,Payload::Duplicate,Payload::Partial,Payload::Full,Payload::Existing})
   for(unsigned steps=payload==Payload::Unique?0u:4u;steps<=4;++steps){
    const auto file=root/("project"+std::to_string(++total)+".mtbx");
    if(!scenario(file,automatic,pending,steps,payload)){
     ++fail;
     std::cout<<"FAIL automatic="<<automatic<<" pending="<<pending<<" moves="<<steps
              <<" payload="<<static_cast<int>(payload)<<'\n';
    }
   }
 std::cout<<"V9 recovery passed="<<total-fail<<" failed="<<fail<<" total="<<total<<'\n';
 return fail?1:0;
}
