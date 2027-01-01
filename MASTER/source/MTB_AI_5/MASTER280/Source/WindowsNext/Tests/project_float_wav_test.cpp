#include "../Source/Core/hybrid_engine.hpp"
#include "../Source/AppShell/timeline_audio.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace mtb;
using namespace mtb::sim_make;
namespace fs=std::filesystem;
constexpr unsigned rate=48000,frames=14400;
void recording(const fs::path& path,unsigned channels,bool extended,unsigned fault,std::uint32_t bits){
 std::ofstream out(path,std::ios::binary);
 auto le=[&](std::uint32_t v,unsigned n=4){for(unsigned i=0;i<n;++i)out.put(static_cast<char>(v>>(i*8)));};
 unsigned size=frames*channels*4;
 out<<"RIFF";le((extended?60:36)+size);out<<"WAVEfmt ";le(extended?40:16);
 le(extended?65534:3,2);le(channels,2);le(rate);le(rate*channels*4);le(channels*4,2);le(32,2);
 if(extended){
  le(22,2);le(32,2);le(channels==6?63u:channels==2?3u:4u);
  le(3);le(0x00100000);le(0xaa000080);le(0x719b3800);
 }
 out<<"data";le(size);
 for(unsigned i=0;i<frames;++i)for(unsigned c=0;c<channels;++c)
  le(i==fault&&c+1==channels?bits:0x3e800000u); // +0.25
 out.close();if(!out)throw std::runtime_error("fixture write");
}
int passed=0,failed=0;
void check(bool ok,const char* what){
 if(ok)++passed;
 else{++failed;std::cerr<<"FAIL "<<what<<"\n";}
}
void trial(const fs::path& root,unsigned channels,bool extended,unsigned fault,std::uint32_t bits){
 const auto from=root/"from",to=root/"to",backup=root/"backup";
 for(auto& dir:{from,to,backup})fs::create_directories(dir);
 const auto project=from/"film.mtbx";
 const std::string name="recording.WaV";
 recording(from/name,channels,extended,frames,0);
 auto h=std::make_unique<hybrid::HybridEngine>();
 ProjectSetup setup;setup.project_name="Float playback";setup.engine=EngineId::Fighting;setup.physics=stage::PhysicsProvider::MTBX;
 if(!h->create_project(setup))throw std::runtime_error("create");
 h->set_project_asset_root(from);
 auto& s=h->project();
 if(!s.add_asset({501,setup.engine,AssetKind::Audio,"Take",name,"",AssetState::Imported})||
    !s.media_timeline().add({1,1,501,MediaClipKind::Audio,0,0,100,{}},s.assets())||
    !s.media_timeline().add({2,1,501,MediaClipKind::Audio,100,100,150,{}},s.assets())||
    !h->save_project_file(project))throw std::runtime_error("save");
 recording(from/name,channels,extended,fault,bits);
 hybrid::ProjectIntegrityReport report;
 check(!h->inspect_project_file_integrity(project,report)&&report.issues.size()==1&&
       report.issues[0].status==hybrid::AssetIntegrityStatus::UnreadableFile&&
       report.broken_timeline_clips.size()==2,"integrity must flag both clips");
 auto reader=std::make_unique<hybrid::HybridEngine>();
 setup.project_name="Unsaved";
 if(!reader->create_project(setup))throw std::runtime_error("reader");
 check(!reader->load_project_file(project)&&reader->project().setup().project_name=="Unsaved","open must preserve the active project");
 check(!h->save_project_file(to/"film.mtbx")&&!fs::exists(to/name)&&!fs::exists(to/"film.mtbx"),"Save As must refuse before copying");
 hybrid::MissingAssetRecoveryReport recovery;
 recording(backup/name,channels,extended,fault,bits);
 check(!h->recover_missing_assets({backup},recovery)&&recovery.unresolved_asset_ids.size()==1,"bad replacement");
 recording(backup/name,channels,extended,frames,0);
 check(h->recover_missing_assets({backup},recovery)&&recovery.recovered_asset_ids.size()==1&&
       recovery.already_valid==0,"replace damaged existing file");
 check(reader->load_project_file(project),"reopen recovered recording");
 auto& session=reader->project();
 auto& clock=session.media_playback();
 audio::AudioMixer mixer;app::TimelineAudio preview(mixer);
 auto update=[&]{return preview.update(session.media_timeline(),clock,[](std::uint64_t,audio::DecodedWav&){return false;});};
 auto audible=[&]{float pair[2]{};return mixer.mix(pair,1,rate,2)&&std::abs(pair[0]-.25f)<1e-6f&&std::abs(pair[1]-.25f)<1e-6f;};
 check(clock.play()&&update()&&audible()&&clock.seek(249)&&update()&&audible(),"stream and seek after relink");
 preview.reset();
 recording(from/name,channels,extended,12000,bits);
 check(audio::covers_wav_range(from/name,250)&&!audio::covers_wav_range(from/name,251),"exclusive trim");
}
}
int main(){
 const auto root=fs::temp_directory_path()/("mtb_float_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 if(!fs::create_directory(root))return 1;
 struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 unsigned trial_id=0;
 for(unsigned channels:{1u,2u,6u})for(bool extended:{false,true}){
  trial(root/std::to_string(trial_id++),channels,extended,0,0x7fc00000);
  trial(root/std::to_string(trial_id++),channels,extended,2048,0x7f800000);
  trial(root/std::to_string(trial_id++),channels,extended,11999,0xff800000);
 }
 std::cout<<"WAV trials="<<trial_id<<" passed="<<passed<<" failed="<<failed<<"\n";
 return failed!=0;
}
