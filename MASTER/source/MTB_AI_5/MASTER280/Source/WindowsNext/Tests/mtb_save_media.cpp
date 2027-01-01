// Private integration regression. Compile with WindowsNext/Tests as an include directory.
// Link audio_optional_codec_decoder.cpp. Exit 41 or 42 counts unsafe Save As outcomes.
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
}
#include <chrono>
#include <cstdio>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <thread>
using namespace mtb;
using namespace mtb::sim_make;
namespace fs=std::filesystem;
using Bytes=std::vector<std::uint8_t>;
static Bytes read_bytes(const fs::path& file){
 std::ifstream in(file,std::ios::binary);
 return {(std::istreambuf_iterator<char>(in)),{}};
}
static void write_bytes(const fs::path& file,const Bytes& bytes){
 std::ofstream out(file,std::ios::binary);
 out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
 out.close();
 if(!out)throw std::runtime_error("write failed");
}
int main(){
 // Two distinct valid 1x1 RGBA PNGs. A replacement can be decodable and still be wrong.
 const Bytes png={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,1,8,6,0,0,0,31,21,196,137,0,0,0,13,73,68,65,84,120,156,99,224,117,216,248,31,0,3,90,1,254,207,92,22,215,0,0,0,0,73,69,78,68,174,66,96,130};
 const Bytes other={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,1,8,6,0,0,0,31,21,196,137,0,0,0,13,73,68,65,84,120,156,99,224,115,216,248,31,0,3,94,1,255,204,72,247,23,0,0,0,0,73,69,78,68,174,66,96,130};
 const auto root=fs::temp_directory_path()/("mtb_png_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 if(!fs::create_directory(root))return 1;
 struct Cleanup{fs::path dir;~Cleanup(){std::error_code ec;fs::remove_all(dir,ec);}} cleanup{root};
 const auto original=root/"original",copy=root/"copy",backup=root/"backup";
 const std::string name="Assets/import_1.png";
 for(const auto& dir:{original,copy,backup})fs::create_directories(dir/"Assets");
 const auto input=root/"source.png";
 write_bytes(input,png);
 auto h=std::make_unique<hybrid::HybridEngine>();
 ProjectSetup setup;setup.project_name="PNG round trip";setup.engine=EngineId::Fighting;setup.physics=stage::PhysicsProvider::MTBX;
 if(!h->create_project(setup))return 2;
 h->set_project_asset_root(original);
 auto& session=h->project();
 auto& pipeline=h->asset_imports();
 // Mirror the browser's copy and decimal FNV-1a result after image validation.
 AssetRecord pending{1,setup.engine,AssetKind::Background,"Import 1",name,"",AssetState::Pending};
 if(!pipeline.start(session,pending,[input,destination=original/name](){
  auto bytes=read_bytes(input);
  std::uint64_t hash=14695981039346656037ull;
  for(auto byte:bytes){hash^=byte;hash*=1099511628211ull;}
  if(!fs::copy_file(input,destination))throw std::runtime_error("copy failed");
  return hybrid::DecodedAsset<Bytes>{std::move(bytes),"fnv1a64:"+std::to_string(hash)};
 }))return 3;
 hybrid::AssetImportCompletion<Bytes> result;
 const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
 while(!pipeline.poll(result)){
  if(std::chrono::steady_clock::now()>=deadline)return 4;
  std::this_thread::sleep_for(std::chrono::milliseconds(1));
 }
 if(result.state!=AssetState::Imported||!result.image||*result.image!=png||
    result.content_hash!="fnv1a64:3936422418215646223")return 5;
 if(!session.media_timeline().add({1,1,1,MediaClipKind::Image,0,0,1000,{}},session.assets()))return 6;
 const std::string sound="Assets/voice.WAV";
 recording(original/sound,6,true,frames,0);
 const auto take=read_bytes(original/sound);
 if(!session.add_asset({2,setup.engine,AssetKind::Audio,"Take",sound,"",AssetState::Imported})||
    !session.media_timeline().add({2,2,2,MediaClipKind::Audio,0,0,100,{}},session.assets())||
    !session.media_timeline().add({3,2,2,MediaClipKind::Audio,100,100,150,{}},session.assets()))return 20;
 const auto project=copy/"film.mtb";
 if(!h->save_project_file(original/"first.mtb")||!h->save_project_file(project))return 21;
 h.reset();
 fs::rename(original,root/"offline");
 auto reader=std::make_unique<hybrid::HybridEngine>();
 if(!reader->load_project_file(project)||read_bytes(copy/name)!=png||read_bytes(copy/sound)!=take)return 22;
 if(!reader->rename_project_asset(2,"Dialogue")||!reader->save_project_file(project))return 23;
 const fs::path history=copy/"film.mtb.bak1";
 if(!fs::is_regular_file(history))return 24;
 const auto saved=read_bytes(project),previous=read_bytes(history);
 std::cout<<"PASS copied PNG + six-channel float, 3 clips, source offline, created backup\n";
 write_bytes(copy/name,other);
 recording(copy/sound,6,true,2048,0x7fc00000);
 const auto broken=read_bytes(copy/sound);
 hybrid::ProjectIntegrityReport status;
 if(reader->validate_project_integrity(status)||status.issues.size()!=2||status.broken_timeline_clips.size()!=3)return 25;
 const bool same=reader->save_project_file(project);
 auto fresh=std::make_unique<hybrid::HybridEngine>();
 std::cout<<"Same root save="<<same<<" current unchanged="<<(read_bytes(project)==saved)
          <<" previous unchanged="<<(read_bytes(history)==previous)
          <<" reopen="<<fresh->load_project_file(project)<<std::endl;
 if(same||read_bytes(project)!=saved||read_bytes(history)!=previous)return 26;
 const auto brokenCopy=root/"bad"/"bad.mtb";
 if(reader->save_project_file(brokenCopy)||fs::exists(brokenCopy)||fs::exists(root/"bad"/name))return 34;
 write_bytes(copy/sound,take);
 const auto pngCopy=root/"png_only"/"bad.mtb";
 // A changed image should stop the copy before creating a project or emitting assets.
 const bool accepted=reader->save_project_file(pngCopy);
 const bool changed_escaped=accepted||fs::exists(pngCopy)||fs::exists(root/"png_only"/name)||fs::exists(root/"png_only"/sound);
 std::cout<<"Changed PNG Save As="<<accepted<<" changed bytes copied="<<(read_bytes(root/"png_only"/name)==other)
          <<" reopen="<<fresh->load_project_file(pngCopy)<<std::endl;
 recording(copy/sound,6,true,2048,0x7fc00000);
 write_bytes(backup/name,other);
 write_bytes(backup/sound,broken);
 hybrid::MissingAssetRecoveryReport report;
 if(reader->recover_missing_assets({backup},report)||report.unresolved_asset_ids.size()!=2||
    read_bytes(copy/name)!=other||read_bytes(copy/sound)!=broken)return 27;
 std::cout<<"PASS 2 damaged assets, 3 broken clips, bad replacements refused, current and previous V9 files unchanged\n";
 write_bytes(backup/name,png);
 write_bytes(backup/sound,take);
 if(!reader->recover_missing_assets({backup},report)||report.recovered_asset_ids.size()!=2||
    read_bytes(copy/name)!=png||read_bytes(copy/sound)!=take||!reader->validate_project_integrity(status))return 28;
 // Keep the repaired session alive for the final Save As collision test.
 fs::rename(backup,root/"also_offline");
 for(const auto& file:{history,project}){
  auto active=std::make_unique<hybrid::HybridEngine>();
  if(!active->load_project_file(file)||!active->validate_project_integrity(status))return 29;
  auto& film=active->project();
  const auto* asset=film.assets().find(2);
  if(!asset||asset->logical_name!=(file==history?"Take":"Dialogue")||!film.media_timeline().find(1))return 30;
  auto& clock=film.media_playback();
  audio::AudioMixer mixer;
  app::TimelineAudio preview(mixer);
  if(!clock.play())return 31;
  for(unsigned ms:{0,99,100,249}){
   if(!clock.seek(ms)||!preview.update(film.media_timeline(),clock,[](std::uint64_t,audio::DecodedWav&){return false;}))return 32;
   float pair[2]{};
   if(!mixer.mix(pair,1,rate,2)||std::abs(pair[0]-.25f)>1e-6f||std::abs(pair[1]-.25f)>1e-6f)return 33;
  }
  std::cout<<"PASS recovered "<<file.filename()<<" image and audio, 4 stereo sample checks\n";
 }
 const auto another=root/"another";
 fs::create_directories(another/"Assets");
 write_bytes(another/name,other);
 const bool copied=reader->save_project_file(another/"new.mtb");
 std::cout<<"Valid Save As="<<copied<<" prior different PNG retained="<<(read_bytes(another/name)==other)
          <<" replaced="<<(read_bytes(another/name)==png)<<" reopen="<<fresh->load_project_file(another/"new.mtb")<<std::endl;
 const bool lost_destination=copied||read_bytes(another/name)!=other||fs::exists(another/"new.mtb")||fs::exists(another/sound);
 const unsigned failures=unsigned(changed_escaped)+unsigned(lost_destination);
 std::cout<<"Save As safeguards failed="<<failures<<"/2"<<std::endl;
 return failures?40+int(failures):0;
}
