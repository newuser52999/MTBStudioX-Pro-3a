#include "../Source/Core/media_timeline_audio_preview.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace mtb::audio;
using namespace mtb::sim_make;
namespace fs=std::filesystem;
static void require(bool ok){
 if(!ok)throw std::runtime_error("audio cut fixture");
}
static void write_wave(const fs::path& path,unsigned rate,unsigned frames){
 std::ofstream out(path,std::ios::binary);
 auto le=[&](unsigned v,unsigned n){while(n--){out.put(static_cast<char>(v&255));v>>=8;}};
 out<<"RIFF";le(36+frames*2,4);out<<"WAVEfmt ";le(16,4);le(1,2);le(1,2);
 le(rate,4);le(2*rate,4);le(2,2);le(16,2);out<<"data";le(2*frames,4);
 for(unsigned i=0;i<frames;++i)le(1024+i%8192,2);
 out.close();require(bool(out));
}
enum class Cut{Whole,Single,Triple,Lead,Seek,Gap,Slip,Track,Asset,Short,Overlap,Edit};
static bool check(const fs::path& root,bool stream,unsigned rate,Cut cut){
 const auto name=stream?"take.wav":"take.ogg";
 AssetCatalog assets;
 for(unsigned i:{1u,2u})
  require(assets.add({i,EngineId::Fighting,AssetKind::Audio,"Take",name,"",AssetState::Imported}));
 MediaTimeline timeline;
 timeline.bind_audio_root(root);
 // A 10 ms selection starts 2 ms into the recording.
 require(timeline.add({10,1,1,MediaClipKind::Audio,0,2,10,{}},assets));
 if(cut!=Cut::Whole)require(timeline.split(10,3,11,assets));
 if(cut==Cut::Triple||cut==Cut::Seek||cut==Cut::Lead)require(timeline.split(11,6,12,assets));
 if(cut==Cut::Gap)require(timeline.move(11,4,assets));
 if(cut==Cut::Slip)require(timeline.trim(11,3,6,6,assets));
 if(cut==Cut::Short)require(timeline.trim(11,3,5,20,assets));
 if(cut==Cut::Track||cut==Cut::Asset){
  require(timeline.remove(11));
  require(timeline.add({11,cut==Cut::Track?2u:1u,cut==Cut::Asset?2u:1u,MediaClipKind::Audio,3,5,7,{}},assets));
 }
 if(cut==Cut::Overlap)require(timeline.add({40,2,1,MediaClipKind::Audio,0,2,10,{}},assets));
 MediaTimelinePlayback clock(&timeline);
 AudioMixer mixer;
 MediaTimelineAudioPreview preview(mixer);
 auto frame=[rate](unsigned ms){return ms*rate/1000;};
 auto sample=[](unsigned i){return float(1024+i%8192)/32768.f;};
 if(stream)require(preview.add_stream(1,root/name));
 else{
  DecodedWav pcm;
  pcm.format.channels=1;pcm.format.sample_rate=rate;
  for(unsigned i=0;i<frame(12);++i)pcm.samples.push_back(sample(i));
  require(preview.add_asset(1,std::move(pcm)));
 }
 require(clock.play());
 if(!preview.update(clock))return false;
 unsigned start=frame(2),end=frame(12);
 if(cut==Cut::Seek){
  require(clock.seek(4));
  if(!preview.update(clock))return false;
  start=frame(6);
 }
 if(cut==Cut::Edit){
  require(timeline.remove(11));
  if(!preview.update(clock))return false;
 }
 if(cut==Cut::Gap||cut==Cut::Slip||cut==Cut::Track||cut==Cut::Asset||
    cut==Cut::Short||cut==Cut::Edit)end=frame(5);
 const auto voices=cut==Cut::Overlap?2u:1u;
 if(mixer.active_voices()!=voices)return false;
 if(cut==Cut::Lead){
  // The device has rendered further than the UI. Reopening at 4 ms
  // would repeat part of the audio already queued.
  std::vector<float> queued(frame(5));
  require(mixer.mix(queued.data(),queued.size(),rate,1));
  start+=static_cast<unsigned>(queued.size());
  clock.advance(4);
  if(!preview.update(clock))return false;
 }
 std::vector<float> out(end-start+8);
 require(mixer.mix(out.data(),out.size(),rate,1));
 for(unsigned i=0;i<out.size();++i)
  if(out[i]!=(start+i<end?voices*sample(start+i):0.f))return false;
 clock.pause();
 return preview.update(clock)&&!mixer.active_voices();
}
int main(){
 auto root=fs::temp_directory_path()/("audio_cut_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 require(fs::create_directory(root));
 struct Clean{fs::path p;~Clean(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 unsigned count=0,failed=0;
 for(unsigned rate:{8000u,11025u,44100u,48000u,96000u,192000u}){
  write_wave(root/"take.wav",rate,12*rate/1000);
  for(bool stream:{false,true})for(unsigned k=0;k<=static_cast<unsigned>(Cut::Edit);++k){
   ++count;
   if(!check(root,stream,rate,static_cast<Cut>(k))){
    ++failed;std::cerr<<"FAIL rate="<<rate<<" stream="<<stream<<" cut="<<k<<'\n';
   }
  }
 }
 std::cout<<"audio cut cases="<<count<<" passed="<<count-failed<<" failed="<<failed<<'\n';
 return failed?1:0;
}
