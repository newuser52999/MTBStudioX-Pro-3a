#include "../Source/Core/hybrid_project_files.hpp"
#include "../Source/AppShell/autosave.hpp"
#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace mtb::sim_make;
namespace fs=std::filesystem;
namespace detail=mtb::sim_make::project_file_detail;

void require(bool ok){
 if(!ok)throw std::runtime_error("distinct project fixture");
}
std::unique_ptr<HybridProjectSession> scene(unsigned revision,unsigned kind=0){
 auto s=std::make_unique<HybridProjectSession>();
 ProjectSetup setup;
 setup.project_name="Film";
 setup.engine=EngineId::TransportTycoon;
 setup.physics=mtb::stage::PhysicsProvider::None;
 require(s->create(setup));
 auto stage=s->stage_config();
 stage.camera_x=1000.f+revision;
 require(s->restore_stage_config(stage));
 for(unsigned id:{47u,5u,71u}){
  if(kind&1u)require(s->restore_character_skeleton(id,{{"root",-1,{float(id),0,0}}}));
  mtb::sprites::PlaybackState playback{};
  playback.time_ms=id+.25;
  if(kind&2u)require(s->restore_stored_character_animation(id,{},playback));
 }
 return s;
}
bool matches(const fs::path& p,unsigned revision){
 auto s=std::make_unique<HybridProjectSession>();
 return load_project_file(p,*s)&&s->stage_config().camera_x==1000.f+revision;
}
fs::path slot(const fs::path& file,unsigned i){
 return detail::suffixed_path(file,".bak"+std::to_string(i));
}
bool unchanged(const fs::path& file,unsigned kind,unsigned depth){
 for(unsigned i=depth;i;--i)require(save_project_file(file,*scene(i),depth));
 require(save_project_file(file,*scene(0,kind),depth));
 const auto copy=detail::suffixed_path(file,".original");
 require(fs::copy_file(file,copy));
 auto loaded=std::make_unique<HybridProjectSession>();
 for(unsigned iteration=0;iteration<3;++iteration){
  require(load_project_file(file,*loaded));
  if(!save_project_file(file,*loaded,depth))return false;
  for(unsigned i=1;i<=depth;++i)if(!matches(slot(file,i),i))return false;
  if(!detail::identical_files(copy,file))return false;
 }
 // A real change of the same serialized width must still rotate.
 auto stage=loaded->stage_config();stage.camera_x=1009;
 require(loaded->restore_stage_config(stage));
 if(!save_project_file(file,*loaded,depth)||!matches(file,9)||!detail::identical_files(copy,slot(file,1)))return false;
 for(unsigned i=2;i<=depth;++i)if(!matches(slot(file,i),i-1))return false;
 require(load_project_file(file,*loaded));
 if(kind&1u){
  const auto* skel=loaded->character_skeleton(47);
  if(!skel||skel->bones().front().translation.x!=47)return false;
 }
 return !(kind&2u)||loaded->stored_character_animations().at(71).playback.time_ms==71.25;
}
bool late_change(const fs::path& file){
 auto s=scene(0,3);
 for(unsigned id=100;id<450;++id)
  require(s->restore_character_skeleton(id,{{"root",-1,{float(id),0,0}}}));
 require(s->dialogue().add({7,1000,2500,"Line A","en",0}));
 require(save_project_file(file,*scene(1),1)&&save_project_file(file,*s,1));
 auto copy=detail::suffixed_path(file,".original");
 require(fs::copy_file(file,copy));
 auto loaded=std::make_unique<HybridProjectSession>();
 require(load_project_file(file,*loaded));
 const bool kept=save_project_file(file,*loaded,1)&&matches(slot(file,1),1)&&detail::identical_files(copy,file);
 // Change a real field after the streaming comparator's first block.
 std::ifstream in(file,std::ios::binary);
 std::ostringstream data;
 data<<in.rdbuf();
 in.close();
 auto bytes=data.str();
 const auto pos=bytes.find("Line A");
 require(pos!=std::string::npos&&pos>8192);
 bytes[pos+5]='B';
 std::istringstream edit(bytes);
 require(load_project(edit,*loaded));
 if(!save_project_file(file,*loaded,1)||!load_project_file(file,*loaded)||
    loaded->dialogue().cues().front().text!="Line B"||!detail::identical_files(copy,slot(file,1)))return false;
 return kept;
}
bool duplicate(const fs::path& file,unsigned depth,unsigned newer,unsigned older,int interrupt){
 for(unsigned i=depth+1;i;--i)require(save_project_file(file,*scene(i-1),depth));
 fs::copy_file(slot(file,newer),slot(file,older),fs::copy_options::overwrite_existing);
 if(interrupt>=0){
  detail::BackupRotationTransaction tx{file,depth};
  std::vector<detail::BackupMove> moves;
  require(tx.plan_moves(moves));
  if(static_cast<unsigned>(interrupt)>moves.size())return false;
  require(detail::write_verified_temp(detail::suffixed_path(file,".tmp"),*scene(90)));
  require(fs::copy_file(file,detail::suffixed_path(file,".bak.tmp")));
  require(detail::write_journal(detail::suffixed_path(file,".bak.journal"),detail::JournalPhase::Rotating,moves));
  for(int i=0;i<interrupt;++i){
   const auto& move=moves[static_cast<unsigned>(i)];
   fs::rename(detail::suffixed_path(file,move.from_suffix),detail::suffixed_path(file,move.to_suffix));
  }
  if(!recover_project_backups(file,depth)||!recover_project_backups(file,depth))return false;
  for(unsigned i=1;i<=depth;++i)if(!matches(slot(file,i),i==older?newer:i))return false;
 }
 if(!save_project_file(file,*scene(91),depth)||!matches(file,91))return false;
 for(unsigned i=1;i<=depth;++i)if(!matches(slot(file,i),i<=older?i-1:i))return false;
 return true;
}
}
int main(){
 const auto dir=fs::temp_directory_path()/("distinct_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 if(!fs::create_directory(dir))return 2;
 struct Cleanup{fs::path dir;~Cleanup(){std::error_code ec;fs::remove_all(dir,ec);}} cleanup{dir};
 unsigned total=0,failed=0;
 auto path=[&](bool automatic){
  auto file=dir/(std::to_string(++total)+".mtbx");
  return automatic?mtb::app::autosave_path(file):file;
 };
 for(unsigned kind=0;kind<=3;++kind){
  unsigned misses=0;
  for(bool automatic:{false,true})for(unsigned depth:{1u,2u,3u})
   misses+=!unchanged(path(automatic),kind,depth);
  std::cout<<"reopen kind="<<kind<<" failed="<<misses<<"/6\n";
  failed+=misses;
 }
 unsigned losses=0;
 for(bool automatic:{false,true})for(unsigned depth:{3u,5u})
  for(unsigned newer=1;newer<depth;++newer)for(unsigned older=newer+1;older<=depth;++older)
   for(int prefix=-1;prefix<=int(older)+1;++prefix)
    losses+=!duplicate(path(automatic),depth,newer,older,prefix);
 failed+=losses;
 std::cout<<"duplicate history failed="<<losses<<"/"<<total-24<<"\n";
 unsigned wide=0;
 for(bool automatic:{false,true})wide+=!late_change(path(automatic));
 failed+=wide;
 std::cout<<"multi-block failed="<<wide<<"/2\n";
 std::cout<<"distinct history passed="<<total-failed<<" failed="<<failed<<" total="<<total<<"\n";
 return failed?1:0;
}
