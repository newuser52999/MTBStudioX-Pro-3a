#include "../Source/Core/hybrid_project_files.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
using namespace mtb::sim_make;
namespace fs=std::filesystem;
namespace detail=mtb::sim_make::project_file_detail;
void require(bool ok){
 if(!ok)throw std::runtime_error("snapshot retry fixture");
}
std::unique_ptr<HybridProjectSession> scene(unsigned revision){
 auto s=std::make_unique<HybridProjectSession>();
 ProjectSetup setup;
 setup.project_name="Retry";
 setup.engine=EngineId::TransportTycoon;
 setup.physics=mtb::stage::PhysicsProvider::None;
 require(s->create(setup));
 auto stage=s->stage_config();
 stage.camera_x=1000.f+revision;
 require(s->restore_stage_config(stage));
 return s;
}
bool matches(const fs::path& p,unsigned revision){
 auto s=std::make_unique<HybridProjectSession>();
 return load_project_file(p,*s)&&s->stage_config().camera_x==1000.f+revision;
}
void write(const fs::path& p,const std::string& data){
 std::ofstream out(p,std::ios::binary);
 out<<data;
 out.close();
 require(bool(out));
}
std::string bytes(const fs::path& p){
 std::ifstream in(p,std::ios::binary);
 require(bool(in));
 return {std::istreambuf_iterator<char>(in),{}};
}
enum class Mode { Gap,Full,Distinct,Directory,Alias,AliasFull };
bool retry(const fs::path& p,bool interrupted,Mode mode){
 const auto temp=detail::suffixed_path(p,".tmp");
 const auto backup=detail::suffixed_path(p,".bak1");
 const auto slot=[&](unsigned i){
  return interrupted?detail::interrupted_path(temp,i):
         detail::suffixed_path(p,".damaged."+std::to_string(i));
 };
 require(save_project_file(p,*scene(1))&&save_project_file(p,*scene(2)));
 const auto source=interrupted?temp:p;
 if(interrupted)require(save_project_file(temp,*scene(3)));
 else write(p,std::string(9000,'X')+"A");
 const auto original=bytes(source);
 const auto primary=bytes(p);
 const auto previous=bytes(backup);
 const bool full=mode==Mode::Full||mode==Mode::Distinct||mode==Mode::AliasFull;
 const bool alias=mode==Mode::Alias||mode==Mode::AliasFull;
 const bool reuse=mode==Mode::Gap||mode==Mode::Full;
 const bool blocked=mode==Mode::Distinct||mode==Mode::AliasFull;
 const auto last=detail::preserved_slots;
 if(mode==Mode::Directory)require(fs::create_directory(slot(1)));
 if(alias)fs::create_symlink(source.filename(),slot(1));
 if(reuse)require(fs::copy_file(source,slot(last)));
 // A late one-byte difference must not be treated as an existing copy.
 for(unsigned i=alias?2:1;full&&i<=last-unsigned(reuse);++i){
  auto other=original;
  other.back()=char('B'+i);
  write(slot(i),other);
 }
 const bool saved=save_project_file(p,*scene(4));
 if(alias&&!fs::is_symlink(fs::symlink_status(slot(1))))return false;
 if(mode==Mode::Directory&&!fs::is_directory(slot(1)))return false;
 for(unsigned i=alias?2:1;full&&i<=last-unsigned(reuse);++i){
  auto other=original;
  other.back()=char('B'+i);
  if(bytes(slot(i))!=other)return false;
 }
 if(saved==blocked)return false;
 if(blocked)return bytes(p)==primary&&bytes(source)==original&&bytes(backup)==previous;
 if(!matches(p,4)||!matches(backup,interrupted?2:1)||fs::exists(temp))return false;
 const auto rescue=slot(reuse?last:2);
 return fs::is_regular_file(fs::symlink_status(rescue))&&bytes(rescue)==original&&
        (!interrupted||matches(rescue,3))&&(mode!=Mode::Gap||!fs::exists(slot(1)));
}
}
int main(){
 const auto dir=fs::temp_directory_path()/("mtb-retry-"+std::to_string(
    std::chrono::steady_clock::now().time_since_epoch().count()));
 require(fs::create_directory(dir));
 struct Cleanup{fs::path dir;~Cleanup(){std::error_code ec;fs::remove_all(dir,ec);}} cleanup{dir};
 std::error_code ec;
 fs::create_symlink("missing",dir/"probe",ec);
 const bool links=!ec;
 unsigned failures=0,total=0;
 for(bool autosave:{false,true})for(bool interrupted:{false,true})
  for(auto mode:{Mode::Gap,Mode::Full,Mode::Distinct,Mode::Directory,Mode::Alias,Mode::AliasFull}){
   if(!links&&(mode==Mode::Alias||mode==Mode::AliasFull))continue;
   const auto p=dir/(std::to_string(++total)+(autosave?".autosave.mtbx":".mtbx"));
   if(!retry(p,interrupted,mode)){
    ++failures;
    std::cout<<"failed autosave="<<autosave<<" interrupted="<<interrupted<<" mode="<<int(mode)<<'\n';
   }
  }
 std::cout<<"retry="<<total-failures<<"/"<<total<<" symlinks="<<links<<'\n';
 return failures?1:0;
}
