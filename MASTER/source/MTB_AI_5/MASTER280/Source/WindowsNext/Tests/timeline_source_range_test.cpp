#include "../Source/Core/media_timeline_audio_preview.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace mtb::audio;
using namespace mtb::sim_make;
namespace fs=std::filesystem;
static void require(bool ok){
 if(!ok)throw std::runtime_error("timeline source range fixture");
}
static void write_wave(const fs::path& path,unsigned rate,unsigned frames){
 std::ofstream out(path,std::ios::binary);
 auto le=[&](unsigned v,unsigned n){while(n--){out.put(static_cast<char>(v&255));v>>=8;}};
 out<<"RIFF";le(36+frames*2,4);out<<"WAVEfmt ";le(16,4);le(1,2);le(1,2);
 le(rate,4);le(2*rate,4);le(2,2);le(16,2);out<<"data";le(2*frames,4);
 for(unsigned i=0;i<frames;++i)le(8192,2);
 out.close();require(bool(out));
}
static bool scenario(const fs::path& root,unsigned rate,unsigned frames,const std::string& name){
 AssetCatalog catalog;
 MediaTimeline timeline;
 timeline.bind_audio_root(root);
 require(catalog.add({1,EngineId::Fighting,AssetKind::Audio,"Take",name,"",AssetState::Imported}));
 // Two clips share one source. Only the second runs past its end.
 require(timeline.add({1,1,1,MediaClipKind::Audio,0,0,3,{}},catalog));
 require(timeline.add({2,2,1,MediaClipKind::Audio,0,2,3,{}},catalog));
 MediaTimelinePlayback clock(&timeline);
 AudioMixer mixer;
 MediaTimelineAudioPreview preview(mixer);
 if(name=="take.wav"){
  write_wave(root/name,rate,frames);
  require(preview.add_stream(1,root/name));
 }else{
  DecodedWav pcm;
  pcm.format.channels=1;pcm.format.sample_rate=rate;
  pcm.samples.assign(frames,0.25f);
  require(preview.add_asset(1,std::move(pcm)));
 }
 require(clock.play());
 auto check=[&](bool both){
  const bool ready=preview.update(clock);
  float sample=0;
  return ready==both&&mixer.active_voices()==(both?2u:1u)&&
         mixer.mix(&sample,1,rate,1)&&sample==(both?0.5f:0.25f);
 };
 if(!check(false))return false;
 require(clock.seek(1));
 if(!check(false))return false;
 // A real partial final millisecond is a valid whole recording.
 require(timeline.trim(2,0,2,2,catalog));
 if(!check(true))return false;
 require(timeline.trim(2,0,2,3,catalog));
 if(!check(false))return false;
 clock.pause();
 return preview.update(clock)&&!mixer.active_voices();
}
int main(){
 const auto root=fs::temp_directory_path()/("mtb_range_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 require(fs::create_directory(root));
 struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 unsigned passed=0,total=0;
 for(auto name:{"take.flac","take.ogg","take.oga","take.wav"}){
  for(unsigned rate:{8000u,11025u,44100u,48000u,96000u,192000u}){
   for(unsigned frames:{rate*3/1000+1,rate*4/1000}){
    ++total;
    if(scenario(root,rate,frames,name))++passed;
   }
  }
 }
 std::cout<<"source range scenarios "<<passed<<"/"<<total<<"\n";
 return passed==total?0:1;
}
