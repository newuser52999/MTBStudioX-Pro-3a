#include "../Source/Core/audio_mixer.hpp"
#include "../Source/Core/wav_decoder.hpp"
#include "../Source/Core/wav_stream_decoder.hpp"
#include "../Source/Core/audio_stream_player.hpp"
#include <thread>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>
using namespace mtb::audio;
static int fail(int code){std::fprintf(stderr,"wav_stream_decoder_test failure: %d\\n",code);return code;}
static void tag(std::vector<std::uint8_t>& b,const char* s){for(int i=0;i<4;++i)b.push_back(static_cast<std::uint8_t>(s[i]));}
static void u16(std::vector<std::uint8_t>& b,unsigned v){b.push_back(v&255);b.push_back((v>>8)&255);}
static void u32(std::vector<std::uint8_t>& b,unsigned v){for(int i=0;i<4;++i)b.push_back((v>>(8*i))&255);}
static std::vector<std::uint8_t> wav(){
 std::vector<std::uint8_t>b;tag(b,"RIFF");u32(b,52);tag(b,"WAVE");tag(b,"fmt ");u32(b,16);
 u16(b,1);u16(b,2);u32(b,48000);u32(b,192000);u16(b,4);u16(b,16);
 tag(b,"data");u32(b,16);
 for(int sample : {8192,16384,24576,-32768}){
  u16(b,static_cast<unsigned>(sample));
  u16(b,static_cast<unsigned>(sample==-32768?sample:-sample));
 }
 return b;
}
// Four milliseconds with impulses after the trim point and a full-scale frame.
static std::vector<std::uint8_t> surround(unsigned count,unsigned mask,bool floating=false){
 const unsigned stride=count*(floating?4u:2u);
 std::vector<std::uint8_t> b;
 tag(b,"RIFF");u32(b,60+32*stride);tag(b,"WAVE");tag(b,"fmt ");u32(b,40);
 u16(b,0xfffe);u16(b,count);u32(b,8000);u32(b,8000*stride);u16(b,stride);u16(b,floating?32:16);
 u16(b,22);u16(b,floating?32:16);u32(b,mask);u32(b,floating?3:1);
 const std::uint8_t tail[]={0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
 b.insert(b.end(),tail,tail+sizeof tail);
 tag(b,"data");u32(b,32*stride);
 for(unsigned frame=0;frame<32;++frame)for(unsigned c=0;c<count;++c){
  if(floating)u32(b,frame==8&&c==count-1?0x7fc00000u:0u);
  else u16(b,frame==8+c?16384u:frame==16?32768u:0u);
 }
 return b;
}
int main(){
 const auto path=std::filesystem::temp_directory_path()/"mtbstudiox_stream_test.wav";
 const auto bytes=wav();{std::ofstream out(path,std::ios::binary);out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));if(!out)return fail(1);}
 AudioStreamBuffer ring(2,2);WavStreamDecoder decoder(2);
 if(!decoder.open(path.string())||decoder.sample_rate()!=48000||decoder.channels()!=2)return fail(2);
 if(decoder.pump(ring)!=2||ring.available_frames()!=2||decoder.finished())return fail(3);
 if(decoder.pump(ring)!=0)return fail(4);
 AudioMixer mixer;auto voice=mixer.play_stream(ring,decoder.sample_rate());
 if(!voice.valid())return fail(5);
 std::array<float,4> output{};
 if(!mixer.mix(output.data(),2,48000,2)||
    output!=std::array<float,4>{{0.25f,-0.25f,0.5f,-0.5f}})return fail(6);
 if(decoder.pump(ring)!=2||!decoder.finished()||!ring.finished())return fail(7);
 if(!mixer.mix(output.data(),2,48000,2)||mixer.active_voices()!=0)return fail(8);
 if(output!=std::array<float,4>{{0.75f,-0.75f,-1.0f,-1.0f}})return fail(9);
 decoder.close();
 AudioStreamPlayer mismatched(2,2,1);
 if(mismatched.start(path.string()))return fail(16);
 AudioStreamPlayer player(2,2,2);
 if(!player.start(path.string())||player.sample_rate()!=48000)return fail(10);
 for(int i=0;i<500&&player.buffer().available_frames()<2;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
 if(player.buffer().available_frames()!=2)return fail(11);
 auto streamed=mixer.play_stream(player.buffer(),player.sample_rate());
 if(!streamed.valid())return fail(12);
 if(!mixer.mix(output.data(),2,48000,2))return fail(13);
 for(int i=0;i<500&&!player.buffer().finished();++i)
  std::this_thread::sleep_for(std::chrono::milliseconds(1));
 if(player.buffer().available_frames()!=2||!player.buffer().finished())return fail(14);
 if(!mixer.mix(output.data(),2,48000,2)||mixer.active_voices()!=0)return fail(15);
 player.stop();
 if(!player.start(path)||player.buffer().finished())return fail(24);
 player.stop();
 if(!player.buffer().finished()||player.running())return fail(25);
 auto write_fixture=[&](const std::vector<std::uint8_t>& data){
  std::ofstream out(path,std::ios::binary);
  out.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.size()));
  out.close();
  return out.good();
 };
 auto invalid=bytes;
 invalid.pop_back();
 if(!write_fixture(invalid)||decoder.open(path.string()))return fail(17);
 invalid=bytes;
 invalid.insert(invalid.end(),bytes.begin()+36,bytes.end());
 invalid[4]=76;
 if(!write_fixture(invalid)||decoder.open(path.string()))return fail(18);
 // Float WAV with a valid first stereo frame and a non-finite second frame.
 auto floats=bytes;
 floats[20]=3;floats[29]=220;floats[30]=5;floats[32]=8;floats[34]=32;
 floats.resize(44);
 u32(floats,0x40000000);u32(floats,0xc0000000);
 u32(floats,0x7fc00000);u32(floats,0x7f800000);
 WavStreamDecoder single(1);
 ring.reset();
 if(!write_fixture(floats)||!single.open(path.string())||single.pump(ring)!=1)return fail(19);
 float left=0,right=0;
 if(ring.pop_frame(left,right)!=StreamRead::Frame||left!=1||right!=-1)return fail(20);
 if(single.pump(ring)!=0||!ring.finished()||ring.available_frames())return fail(21);
 single.close();
 auto extended=bytes;
 extended[4]=76;extended[16]=40;extended[20]=0xfe;extended[21]=0xff;
 const std::uint8_t extension[]={22,0,16,0,3,0,0,0,1,0,0,0,0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
 extended.insert(extended.begin()+36,extension,extension+24);
 if(!write_fixture(extended)||!decoder.open(path))return fail(22);
 decoder.close();
 // Legal vendor extension past the 40-byte prefix. Import and timeline
 // streaming must decode the same four frames without loading opaque data.
 auto vendor=extended;
 vendor.insert(vendor.begin()+60,8192,0);
 vendor[5]=32;vendor[17]=32;vendor[37]=32;
 DecodedWav imported;
 if(!decode_wav(vendor,imported)||!write_fixture(vendor))return fail(34);
 {
  AudioStreamPlayer track(8,8,2);
  if(!track.start(path)||!mixer.play_stream(track.buffer(),track.sample_rate()).valid())return fail(35);
  float actual[8]{};
  if(!mixer.mix(actual,4,48000,2)||mixer.active_voices()||imported.samples.size()!=8)return fail(36);
  for(unsigned i=0;i<8;++i)if(imported.samples[i]!=actual[i])return fail(37);
 }
 // A partial chunk header inside RIFF is truncated metadata. Outside
 // the declared extent, trailing file bytes do not change the waveform.
 auto fragment=bytes;
 for(unsigned n=1;n<=7;++n){
  fragment.push_back('J');
  fragment[4]=static_cast<std::uint8_t>(52+n);
  if(!write_fixture(fragment)||decoder.open(path)||decode_wav(fragment,imported))return fail(38);
  fragment[4]=52;
  if(!write_fixture(fragment)||!decoder.open(path)||!decode_wav(fragment,imported))return fail(39);
  decoder.close();
 }
 auto impossible=extended;
 impossible[38]=17;
 if(!write_fixture(impossible)||decoder.open(path)||decode_wav(impossible,imported))return fail(40);
 extended[59]^=1;
 if(!write_fixture(extended)||decoder.open(path))return fail(23);
 // An odd-sized trailing chunk must include its RIFF padding byte.
 auto unpadded=bytes;
 tag(unpadded,"JUNK");u32(unpadded,1);unpadded.push_back(0);
 unpadded[4]=61;
 if(!write_fixture(unpadded)||decoder.open(path))return fail(26);
 unpadded.push_back(0);unpadded[4]=62;
 if(!write_fixture(unpadded)||!decoder.open(path))return fail(27);
 decoder.close();
 // Some writers omit only the final pad after an odd mono data block.
 // Buffered import and actual streamed playback must produce identical samples.
 for(unsigned width:{1u,3u}){
  std::vector<std::uint8_t> mono;
  tag(mono,"RIFF");u32(mono,36+3*width);tag(mono,"WAVE");tag(mono,"fmt ");u32(mono,16);
  u16(mono,1);u16(mono,1);u32(mono,8000);u32(mono,8000*width);u16(mono,width);u16(mono,8*width);
  tag(mono,"data");u32(mono,3*width);
  for(auto top:{0u,64u,192u}){
   for(unsigned j=1;j<width;++j)mono.push_back(0);
   mono.push_back(static_cast<std::uint8_t>(top));
  }
  DecodedWav buffered;
  if(!decode_wav(mono,buffered)||buffered.samples.size()!=3)return fail(28);
  for(bool pad:{false,true}){
   if(pad){mono.push_back(0);++mono[4];}
   AudioStreamPlayer odd(8,8,1);
   if(!write_fixture(mono)||!odd.start(path))return fail(29);
   if(!mixer.play_stream(odd.buffer(),odd.sample_rate()).valid())return fail(30);
   float out[4]{};
   if(!mixer.mix(out,4,8000,1)||mixer.active_voices()||out[3]!=0)return fail(31);
   for(unsigned i=0;i<3;++i)if(out[i]!=buffered.samples[i])return fail(32);
  }
  mono.resize(mono.size()-2);
  if(!write_fixture(mono)||decoder.open(path)||decode_wav(mono,buffered))return fail(33);
 }
 // A finished queue cannot accept a block. Resetting it must resume at frame zero.
 if(!write_fixture(bytes)||!decoder.open(path))return fail(41);
 ring.reset();ring.finish();
 if(decoder.pump(ring)||decoder.finished())return fail(42);
 ring.reset();
 if(decoder.pump(ring)!=2||ring.pop_frame(left,right)!=StreamRead::Frame||left!=.25f||right!=-.25f)return fail(43);
 decoder.close();
 // Each string describes channels in file order. C and B indicate centre and the half-gain shared channel (LFE or back centre).
 struct Layout{unsigned mask;const char* order;};
 for(auto layout:{Layout{0x33,"LRlr"},Layout{0x603,"LRlr"},Layout{0x107,"LRCB"},
                  Layout{0x3f,"LRCBlr"},Layout{0x60f,"LRCBlr"},Layout{0x63f,"LRCBlrlr"},
                  Layout{0,"LRlr"},Layout{0,"LRCBlr"},Layout{0,"LRCBlrlr"}}){
  const auto count=static_cast<unsigned>(std::char_traits<char>::length(layout.order));
  auto source=surround(count,layout.mask);
  if(!decode_wav(source,imported)||imported.format.channels!=count||!write_fixture(source))return fail(44);
  AudioStreamPlayer track(16,16,2);
  if(!track.start(path,1,3)||!track.buffer().finished()||track.buffer().available_frames()!=16)return fail(45);
  if(!mixer.play_stream(track.buffer(),track.sample_rate()).valid())return fail(46);
  float actual[32]{};
  if(!mixer.mix(actual,16,8000,2)||mixer.active_voices())return fail(47);
  const float k=std::sqrt(.5f);
  const float gain=.5f/(count==4?(layout.mask==0x107?1.5f+k:1+k):1.5f+(count==6?2:3)*k);
  for(unsigned i=0;i<16;++i){
   const char role=i<count?layout.order[i]:' ';
   const float l=role=='L'?1.f:role=='l'||role=='C'?k:role=='B'?.5f:0.f;
   const float r=role=='R'?1.f:role=='r'||role=='C'?k:role=='B'?.5f:0.f;
   if(!(std::abs(actual[2*i]-(i==8?-1.f:l*gain))<1e-6f&&
        std::abs(actual[2*i+1]-(i==8?-1.f:r*gain))<1e-6f))return fail(48);
  }
 }
 for(unsigned mask:{0x33u,0x63fu,0x8000001fu})
  if(!write_fixture(surround(6,mask))||decoder.open(path))return fail(49);
 ring.reset();
 if(!write_fixture(surround(6,0x3f,true))||!decoder.open(path)||!decoder.select_ms(1,3)||
    decoder.pump(ring)||!decoder.failed()||!ring.finished()||ring.available_frames())return fail(50);
 decoder.close();
 std::error_code ec;std::filesystem::remove(path,ec);
 return 0;
}
