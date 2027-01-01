#include "../Source/Core/media_timeline_audio_preview.hpp"
#include <iostream>
#include <stdexcept>

using namespace mtb::audio;
using namespace mtb::sim_make;
namespace {
void require(bool ok){
 if(!ok)throw std::runtime_error("layered timeline fixture");
}
float sample(unsigned id,unsigned frame){
 return float(1024*id+frame%1024)/16384.f;
}
// Each take plays to 10 ms. Changing only the edit boundaries on one
// layer must not change the samples of either layer or add a third voice.
bool check(unsigned rate,unsigned layout,unsigned edit,bool lead){
 AssetCatalog assets;
 AudioMixer mixer;
 MediaTimelineAudioPreview preview(mixer);
 for(unsigned id:{1u,2u}){
  require(assets.add({id,EngineId::Fighting,AssetKind::Audio,"Take",id==1?"a.ogg":"b.ogg","",AssetState::Imported}));
  DecodedWav pcm;
  pcm.format.channels=1;
  pcm.format.sample_rate=rate;
  for(unsigned i=0;i<rate/40;++i)pcm.samples.push_back(sample(id,i));
  require(preview.add_asset(id,std::move(pcm)));
 }
 MediaTimeline timeline;
 const unsigned track=layout==0?2:1;
 const unsigned other=layout==1?2:1;
 const unsigned begin=layout==2?1:0;
 const unsigned offset=layout==3?0:12;
 require(timeline.add({10,1,1,MediaClipKind::Audio,0,0,10,{}},assets));
 require(timeline.add({20,track,other,MediaClipKind::Audio,begin,offset,10-begin,{}},assets));
 if(edit&1)require(timeline.split(10,4,11,assets));
 if(edit&2)require(timeline.split(20,edit==3?4:6,21,assets));
 if(edit==5){
  require(timeline.split(20,5,21,assets));
  require(timeline.split(11,7,12,assets));
 }
 const unsigned from=begin?2:0;
 MediaTimelinePlayback clock(&timeline);
 require(clock.seek(from)&&clock.play()&&preview.update(clock));
 if(mixer.active_voices()!=2)return false;
 auto frames=[&](unsigned ms){return ms*rate/1000;};
 const unsigned a=frames(from),b=frames(offset+from-begin);
 const unsigned end_a=frames(10),end_b=frames(offset+10-begin);
 const auto length=std::max(end_a-a,end_b-b)+8;
 std::vector<float> out(length);
 const auto queued=lead?frames(8-from):0u;
 if(lead){
  require(mixer.mix(out.data(),queued,rate,1));
  clock.advance(6-from);
  if(!preview.update(clock)||mixer.active_voices()!=2)return false;
 }
 require(mixer.mix(out.data()+queued,length-queued,rate,1));
 for(unsigned i=0;i<length;++i){
  const auto expected=(a+i<end_a?sample(1,a+i):0.f)+(b+i<end_b?sample(other,b+i):0.f);
  if(out[i]!=expected)return false;
 }
 clock.pause();
 return preview.update(clock)&&!mixer.active_voices();
}
}
// Cut sixteen overlapping takes on one track at every millisecond.
// Every layer must retain its own source offset across repeated seeks.
static void fragmented(){
 AssetCatalog assets;
 require(assets.add({1,EngineId::Fighting,AssetKind::Audio,"Takes","a.ogg","",AssetState::Imported}));
 MediaTimeline timeline;
 DecodedWav pcm;
 pcm.format.channels=1;
 pcm.format.sample_rate=8000;
 for(unsigned i=0;i<16*512;++i)pcm.samples.push_back(float((i%101)+1)/4096.f);
 AudioMixer mixer;
 MediaTimelineAudioPreview preview(mixer);
 require(preview.add_asset(1,std::move(pcm)));
 for(unsigned ms=0;ms<64;++ms)for(unsigned n=0;n<16;++n){
  const unsigned layer=(n+ms*5)%16;
  require(timeline.add({1+ms*16+n,1,1,MediaClipKind::Audio,ms,64*layer+ms,1,{}},assets));
 }
 MediaTimelinePlayback clock(&timeline);
 for(unsigned ms:{0u,15u,63u,7u,0u}){
  require(clock.seek(ms)&&clock.play()&&preview.update(clock)&&mixer.active_voices()==16);
  const auto frames=(64-ms)*8;
  std::vector<float> out(frames+8);
  require(mixer.mix(out.data(),out.size(),8000,1));
  for(unsigned i=0;i<out.size();++i){
   float expected=0;
   if(i<frames)for(unsigned layer=0;layer<16;++layer)
    expected+=float(((512*layer+8*ms+i)%101)+1)/4096.f;
   require(out[i]==expected);
  }
 }
 clock.pause();
 require(preview.update(clock)&&mixer.active_voices()==0);
}
int main(){
 fragmented();
 std::cout<<"16 layers, 1024 pieces, 5 seek renders passed\n";
 unsigned total=0,failed=0;
 for(unsigned rate:{8000u,11025u,44100u,48000u,96000u,192000u})
  for(unsigned layout=0;layout<5;++layout)
   for(unsigned edit:{0u,1u,2u,3u,5u})for(bool lead:{false,true}){
    ++total;
    if(!check(rate,layout,edit,lead)){
     ++failed;
     std::cerr<<"FAIL rate="<<rate<<" layout="<<layout<<" edit="<<edit<<" lead="<<lead<<'\n';
    }
   }
 std::cout<<"layered passed="<<total-failed<<" failed="<<failed<<" total="<<total<<'\n';
 return failed?1:0;
}
