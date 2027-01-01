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
 if(!ok)throw std::runtime_error("orphan recovery fixture failed");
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

enum class Case {Staged,Evicted,Both,Repeated,Existing,Full,Retry,Rotating,Rollback,Committed,
                 Gap,Duplicate,Partial,Direct,Zero};

static bool scenario(const fs::path& file,Case kind,bool automatic,bool damaged){
 const auto base=automatic?mtb::app::autosave_path(file):file;
 auto slot=[&](const std::string& suffix){return detail::suffixed_path(base,suffix);};
 const auto staged=slot(".bak.tmp"),evicted=slot(".bak.evicting"),first=slot(".bak1");
 auto saved=[&](unsigned i){return detail::interrupted_path(slot(".tmp"),i);};
 auto put=[](const fs::path& p,unsigned id){require(detail::write_verified_temp(p,*scene(id)));};
 const auto journal=slot(".bak.journal");
 const unsigned count=kind==Case::Zero?0:1;
 if(kind==Case::Duplicate)put(base,7);
 else if(damaged)std::ofstream(base)<<"incomplete";
 if(kind==Case::Partial)std::ofstream(staged)<<"incomplete";
 else if(kind!=Case::Evicted&&kind!=Case::Gap)put(staged,7);
 const bool both=kind==Case::Both||kind==Case::Retry||kind==Case::Repeated;
 if(kind==Case::Evicted||both)put(first,1);
 if(kind==Case::Evicted||both||kind==Case::Gap||kind==Case::Committed||
    kind==Case::Rotating||kind==Case::Rollback)put(evicted,kind==Case::Repeated?7:8);
 if(kind==Case::Existing)put(saved(4),7); // intentional gap before a matching copy
 if(kind==Case::Full||kind==Case::Retry){
  for(unsigned i=1;i<=detail::preserved_slots;++i)put(saved(i),20+i);
  if(kind==Case::Retry)require(fs::remove(saved(1)));
  if(recover_project_backups(base,count)||!matches(staged,7))return false;
  for(unsigned i=kind==Case::Full?1:2;i<=detail::preserved_slots;++i)
   if(!matches(saved(i),20+i))return false;
  require(fs::remove(saved(2)));
 }
 if(kind==Case::Rotating||kind==Case::Rollback){
  std::vector<detail::BackupMove> plan{{".bak1",".bak.evicting"}};
  if(kind==Case::Rotating)plan.push_back({".bak.tmp",".bak1"});
  require(detail::write_journal(journal,kind==Case::Rotating?
    detail::JournalPhase::Rotating:detail::JournalPhase::RollbackPending,plan));
 }
 if(kind==Case::Committed)require(detail::write_journal(journal,detail::JournalPhase::Committed,{}));
 if(kind==Case::Direct){
  if(!save_project_file(base,*scene(9),count)||!matches(base,9))return false;
 }
 if(!recover_project_backups(base,count)||!recover_project_backups(base,count)||
    fs::exists(staged)||fs::exists(evicted)||fs::exists(journal))return false;
 if(kind==Case::Partial||kind==Case::Duplicate)
  return !fs::exists(saved(1))&&(kind!=Case::Duplicate||matches(base,7));
 if(kind==Case::Existing&&fs::exists(saved(1)))return false;
 if(kind==Case::Repeated&&fs::exists(saved(2)))return false;
 if((both||kind==Case::Evicted)&&!matches(first,1))return false;
 if(kind==Case::Rollback||kind==Case::Gap){
  if(!matches(first,8))return false;
 }
 // Check the exact restore path used by the existing dialog, including ownership.
 auto found=[&](unsigned id){
  auto load=[&](const fs::path& p){return matches(p,id);};
  const auto hit=automatic?mtb::app::recover_autosave(file,load):mtb::app::recover_project_backup(file,load);
  return !hit.empty()&&mtb::app::recovery_owner(hit)==file;
 };
 if(kind!=Case::Evicted&&kind!=Case::Gap&&!found(7))return false;
 if((kind==Case::Evicted||kind==Case::Gap||kind==Case::Both||kind==Case::Retry||
     kind==Case::Rollback||kind==Case::Committed||kind==Case::Rotating)&&!found(8))return false;
 return true;
}
int main(){
 const auto root=fs::temp_directory_path()/("mtb_orphan_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 require(fs::create_directory(root));
 struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 unsigned total=0,failed=0;
 for(bool automatic:{false,true})for(bool damaged:{false,true})
  for(unsigned i=0;i<=static_cast<unsigned>(Case::Zero);++i){
   auto file=root/("case"+std::to_string(++total)+".mtbx");
   if(!scenario(file,static_cast<Case>(i),automatic,damaged)){
    std::cerr<<"FAIL kind="<<i<<" automatic="<<automatic<<" damaged="<<damaged<<'\n';
    ++failed;
   }
  }
 std::cout<<"V9 orphan recovery passed="<<total-failed<<" failed="<<failed<<" total="<<total<<'\n';
 return failed?1:0;
}
