#include "../Source/Core/audio_asset_importer.hpp"
#include "../Source/Core/hybrid_engine.hpp"
#include "../Source/AppShell/timeline_audio.hpp"
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string_view>

namespace {
using namespace mtb;
using namespace mtb::sim_make;
namespace fs=std::filesystem;
using Bytes=std::vector<std::uint8_t>;
// In ascending WAVE speaker order. C is centre, B is shared LFE or back
// centre, and lower-case l/r are directional surrounds, height or wide.
struct Layout {unsigned mask;std::string_view order;};
constexpr Layout layouts[]={
 {0x33,"LRlr"},{0xf,"LRCB"},{0x3f,"LRCBlr"},
 {0x707,"LRCBlr"},{0x6c3,"LRlrlr"},{0x137,"LRClrB"},{0x500f,"LRCBlr"},
 {0x63f,"LRCBlrlr"},{0xff,"LRCBlrlr"},{0x6cf,"LRCBlrlr"},
 {0x737,"LRClrBlr"},{0x503f,"LRCBlrlr"},{0x2d033,"LRlrlrlr"}
};
Bytes fixture(Layout layout,bool floating){
 const unsigned channels=static_cast<unsigned>(layout.order.size());
 const unsigned stride=channels*(floating?4:2),size=144*stride;
 Bytes b;
 auto tag=[&](const char* s){b.insert(b.end(),s,s+4);};
 auto le=[&](unsigned x,unsigned count=4){while(count--){b.push_back(x&255);x>>=8;}};
 tag("RIFF");le(60+size);tag("WAVE");tag("fmt ");le(40);le(65534,2);le(channels,2);
 le(48000);le(48000*stride);le(stride,2);le(floating?32:16,2);
 le(22,2);le(floating?32:16,2);le(layout.mask);le(floating?3:1);
 le(0x00100000);le(0xaa000080);le(0x719b3800);tag("data");le(size);
 for(unsigned i=0;i<144;++i)for(unsigned c=0;c<channels;++c)
  le(i==48+c||i==95?(floating?0x3f000000u:16384u):0u,floating?4:2);
 return b;
}
bool render(audio::AudioMixer& mixer,Layout layout){
 float out[98]{};
 if(!mixer.mix(out,49,48000,2))return false;
 for(unsigned side=0;side<2;++side){
  auto weight=[side](char c){
   if(c=='B')return .5;
   if(c==(side?'R':'L'))return 1.;
   if(c=='C'||c==(side?'r':'l'))return std::sqrt(.5);
   return 0.;
  };
  double sum=0;
  for(char c:layout.order)sum+=weight(c);
  for(unsigned i=0;i<49;++i){
   const double expected=i==47?.5:i<layout.order.size()?.5*weight(layout.order[i])/sum:0.;
   if(!(std::abs(out[2*i+side]-expected)<1e-6))return false;
  }
 }
 return true;
}
Bytes read(const fs::path& path){
 std::ifstream in(path,std::ios::binary);
 return Bytes(std::istreambuf_iterator<char>(in),{});
}
bool trial(const fs::path& root,Layout layout,const Bytes& bytes){
 const auto a=root/"source",b=root/"copy";
 fs::create_directories(a);fs::create_directories(b);
 const std::string name="take.wav";
 auto imported=audio::AudioAssetImporter::import_bytes(name,bytes);
 if(!imported||imported.asset.metadata.frame_count!=144||
    imported.asset.decoded.speaker_mask!=layout.mask||
    imported.asset.metadata.channels!=layout.order.size())return false;
 std::ofstream file(a/name,std::ios::binary);
 file.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
 file.close();if(!file)return false;
 auto h=std::make_unique<hybrid::HybridEngine>();
 ProjectSetup setup;setup.project_name="WAVE channels";setup.engine=EngineId::Fighting;setup.physics=stage::PhysicsProvider::MTBX;
 if(!h->create_project(setup))return false;
 h->set_project_asset_root(a);
 auto& session=h->project();
 if(!session.add_asset({1,setup.engine,AssetKind::Audio,"Take",name,"fnv1a64:"+std::to_string(imported.asset.metadata.content_hash),AssetState::Imported})||
    !session.media_timeline().add({1,1,1,MediaClipKind::Audio,0,1,1,{}},session.assets())||
    !h->save_project_file(a/"film.mtb"))return false;
 auto reader=std::make_unique<hybrid::HybridEngine>();
 const bool reopened=reader->load_project_file(a/"film.mtb");
 const bool copied=h->save_project_file(b/"film.mtb")&&read(b/name)==bytes;
 audio::AudioMixer mixer;
 audio::MediaTimelineAudioPreview buffered(mixer);
 auto& initial=session.media_playback();
 const bool decoded=buffered.add_asset(1,std::move(imported.asset.decoded))&&
  initial.play()&&buffered.update(initial)&&render(mixer,layout);
 buffered.reset();
 if(!reopened||!copied||!decoded){
  std::cout<<"mask "<<layout.mask<<" reopen "<<reopened<<" copy "<<copied<<" preview "<<decoded<<"\n";
  return false;
 }
 fs::rename(a,root/"offline");
 if(!reader->load_project_file(b/"film.mtb"))return false;
 auto& current=reader->project();
 auto& clock=current.media_playback();
 app::TimelineAudio streamed(mixer);
 auto play=[&](){return streamed.update(current.media_timeline(),clock,[](auto,auto&){return false;})&&
                        streamed.stream_count()==1&&render(mixer,layout);};
 return clock.play()&&play()&&clock.seek(0)&&play();
}
}
int main(int argc,char** argv){
 const auto root=fs::temp_directory_path()/("mtb_layout_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 if(!fs::create_directory(root))return 2;
 struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 unsigned total=0,passed=0;
 for(auto layout:layouts)for(bool floating:{false,true}){
  const auto data=argc==2?read(fs::path(argv[1])/(std::to_string(layout.mask)+(floating?"-pcm_f32le.wav":"-pcm_s16le.wav"))):fixture(layout,floating);
  if(trial(root/std::to_string(++total),layout,data))++passed;
 }
 std::cout<<"layout round trips "<<passed<<"/"<<total<<"\n";
 return passed!=total;
}
