#include "../Source/AppShell/timeline_audio.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace mtb::audio;
using namespace mtb::sim_make;
namespace fs=std::filesystem;
static void require(bool ok){
 if(!ok)throw std::runtime_error("timeline stream repair fixture");
}
static void write_wave(const fs::path& path,unsigned rate,unsigned ms,unsigned channels){
 std::ofstream out(path,std::ios::binary);
 auto le=[&](unsigned v,unsigned n){while(n--){out.put(static_cast<char>(v&255));v>>=8;}};
 const unsigned stride=channels*2,bytes=rate*ms/1000*stride;
 out<<"RIFF";le(36+bytes,4);out<<"WAVEfmt ";le(16,4);le(1,2);le(channels,2);
 le(rate,4);le(stride*rate,4);le(stride,2);le(16,2);out<<"data";le(bytes,4);
 for(unsigned i=0;i<bytes/2;++i)le(8192,2);
 out.close();require(bool(out));
}
enum class Change{Shorten,Extend,Stereo,Mono,Restore,Unchanged};
static bool scenario(const fs::path& root,unsigned rate,Change change,bool stop){
 const auto path=root/"take.wav";
 AssetCatalog assets;
 require(assets.add({1,EngineId::Fighting,AssetKind::Audio,"Take","take.wav","",AssetState::Imported}));
 MediaTimeline timeline;
 timeline.bind_audio_root(root);
 require(timeline.add({1,1,1,MediaClipKind::Audio,0,0,20,{}},assets));
 require(timeline.split(1,10,2,assets));
 MediaTimelinePlayback clock(&timeline);
 AudioMixer mixer;
 mtb::app::TimelineAudio preview(mixer);
 auto update=[&](){return preview.update(timeline,clock,[](auto,auto&){throw std::runtime_error("unexpected decode");return false;});};
 write_wave(path,rate,change==Change::Extend?10:20,change==Change::Mono?2:1);
 require(clock.play()&&update()&&preview.stream_count()==1);
 if(stop)preview.stop();
 else{clock.pause();require(update());}
 require(!mixer.active_voices());
 if(change==Change::Restore){
  require(fs::remove(path));
  require(clock.play()&&!update()&&!mixer.active_voices());
  require(clock.seek(0));
 }
 if(change!=Change::Unchanged)
  write_wave(path,rate,change==Change::Shorten?10:20,change==Change::Stereo?2:1);
 // No project reload, catalog edits or calls to the whole-file loader.
 // One callback crosses the cut before another timer tick can rescue it.
 if(!clock.play()||!update()||preview.stream_count()!=1)return false;
 const auto frames=rate*20/1000;
 std::vector<float> samples(frames);
 if(!mixer.mix(samples.data(),frames,rate,1))return false;
 const auto end=change==Change::Shorten?rate*10/1000:frames;
 for(unsigned i=0;i<frames;++i)if(samples[i]!=(i<end?0.25f:0.f))return false;
 if(change==Change::Shorten&&(!clock.seek(10)||update()||mixer.active_voices()))return false;
 return true;
}
int main(){
 const auto root=fs::temp_directory_path()/("mtb_stream_repair_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 require(fs::create_directory(root));
 struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 unsigned passed=0,total=0;
 for(auto change:{Change::Shorten,Change::Extend,Change::Stereo,Change::Mono,Change::Restore,Change::Unchanged}){
  unsigned count=0;
  for(bool stop:{false,true})for(unsigned rate:{8000u,44100u,48000u,96000u,192000u}){
   ++total;
   if(scenario(root,rate,change,stop))++count;
  }
  std::cout<<"case "<<static_cast<unsigned>(change)<<" "<<count<<"/10\n";
  passed+=count;
 }
 std::cout<<"timeline stream repair "<<passed<<"/"<<total<<"\n";
 return passed==total?0:1;
}
