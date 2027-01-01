#include "../Source/Core/audio_asset_importer.hpp"
#include "../Source/Core/audio_mixer.hpp"
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <vector>

using namespace mtb::audio;
using Bytes=std::vector<std::uint8_t>;

// Three stereo DC steps with opposite signs on left and right. The fixed
// blocks contain 4608 samples each. The variable blocks contain 16,32,19.
// Swapping whole blocks retains valid frame checksums and total duration.
static const Bytes fixed={
 0x66,0x4c,0x61,0x43,0x80,0x00,0x00,0x22,0x12,0x00,0x12,0x00,0x00,0x00,
 0x0e,0x00,0x00,0x0e,0x0b,0xb8,0x02,0xf0,0x00,0x00,0x36,0x00,0x87,0x42,
 0xe0,0x97,0x1a,0x5a,0x87,0xa5,0xa4,0x3d,0x7d,0x42,0x95,0x98,0x55,0xfd,
 0xff,0xf8,0x5a,0x18,0x00,0xd6,0x01,0x00,0x21,0x01,0x00,0x3f,0x6a,0xff,
 0xff,0xf8,0x5a,0x18,0x01,0xd1,0x01,0x00,0x11,0x01,0x00,0x1f,0xbd,0x43,
 0xff,0xf8,0x5a,0x18,0x02,0xd8,0x01,0x00,0x23,0x01,0x00,0x3d,0xec,0x1c,
};
static const Bytes variable={
 0x66,0x4c,0x61,0x43,0x80,0x00,0x00,0x22,0x00,0x10,0x00,0x20,0x00,0x00,
 0x0f,0x00,0x00,0x0f,0x0b,0xb8,0x02,0xf0,0x00,0x00,0x00,0x43,0x00,0x00,
 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
 0xff,0xf9,0x6a,0x18,0x00,0x0f,0xca,0x00,0x08,0x00,0x00,0xf8,0x00,0x9d,
 0xf4,0xff,0xf9,0x6a,0x18,0x10,0x1f,0xed,0x00,0x10,0x00,0x00,0xf0,0x00,
 0x6a,0xa1,0xff,0xf9,0x6a,0x18,0x30,0x12,0x60,0x00,0x18,0x00,0x00,0xe8,
 0x00,0xa0,0x9f,
};
static bool playable(const Bytes& input,bool varying){
 const std::size_t frames=varying?67:13824;
 auto result=AudioAssetImporter::import_bytes("step.flac",input,frames*2);
 if(!result||result.asset.metadata.frame_count!=frames||
    result.asset.metadata.channels!=2||result.asset.metadata.sample_rate!=48000)return false;
 const auto& data=result.asset.decoded.samples;
 if(data.size()!=frames*2)return false;
 AudioMixer mixer;
 if(!mixer.play_from({data.data(),frames,48000,2},0).valid())return false;
 std::vector<float> samples(frames*2);
 if(!mixer.mix(samples.data(),frames,48000,2))return false;
 for(std::size_t i=0;i<frames;++i){
  const unsigned step=i<(varying?16u:4608u)?1u:i<(varying?48u:9216u)?2u:3u;
  const float value=static_cast<float>(step)/16.f;
  if(samples[i*2]!=value||samples[i*2+1]!=-value)return false;
 }
 return !AudioAssetImporter::import_bytes("step.flac",input,frames*2-1);
}
static bool rejected(const Bytes& input){
 DecodedWav out;
 out.samples={0.5f};
 out.format.sample_rate=16000;
 return AudioAssetImporter::import_bytes("step.flac",input).status==AudioImportStatus::InvalidData&&
        !decode_flac(input,out)&&out.samples==std::vector<float>{0.5f}&&out.format.sample_rate==16000;
}
// These tiny frames have one-byte indices. Recompute both checksums so
// the test reaches format validation even for a mid-stream rate change.
static unsigned crc(const std::uint8_t* p,int size,unsigned width,unsigned polynomial){
 unsigned result=0;
 while(size--){
  result^=unsigned(*p++)<<(width-8);
  for(int i=0;i<8;++i){
   const bool high=(result>>(width-1))&1u;
   result=((result<<1)^(high?polynomial:0u))&((1u<<width)-1);
  }
 }
 return result;
}
static void format_code(Bytes& bytes,int offset,int stride,unsigned rate,unsigned depth){
 auto p=bytes.data()+offset;
 p[2]=static_cast<std::uint8_t>((p[2]&0xf0)|rate);
 p[3]=static_cast<std::uint8_t>((p[3]&0xf0)|(depth<<1));
 const auto header=stride-9;
 p[header]=static_cast<std::uint8_t>(crc(p,header,8,7));
 const unsigned checksum=crc(p,stride-2,16,0x8005);
 p[stride-2]=static_cast<std::uint8_t>(checksum>>8);
 p[stride-1]=static_cast<std::uint8_t>(checksum);
}
int main(){
 unsigned passed=0,failed=0;
 for(bool varying:{false,true})for(bool unknown:{false,true}){
  auto check=[&](bool ok,const char* test){
   if(ok)++passed;
   else{++failed;std::cout<<"FAIL "<<test<<" variable="<<varying<<" unknown="<<unknown<<'\n';}
  };
  Bytes data=varying?variable:fixed;
  if(unknown){data[21]&=0xf0;std::fill(data.begin()+22,data.begin()+26,0);}
  check(playable(data,varying),"exact playback");
  const int stride=varying?15:14;
  auto bad=data;
  // The container advertises a different clock or depth than the PCM.
  bad[18]=0x0a;bad[19]=0xc4;bad[20]=0x42; // 44100 Hz, still stereo
  check(rejected(bad),"conflicting STREAMINFO rate");
  bad=data;bad[20]|=1;bad[21]=(bad[21]&15)|0x70; // 24 instead of 16
  check(rejected(bad),"conflicting STREAMINFO depth");
  for(int i=0;i<3;++i){
   bad=data;
   format_code(bad,42+i*stride,stride,10,4);
   check(bad==data,"fixture checksum");
   format_code(bad,42+i*stride,stride,9,4);
   check(rejected(bad),"44100 Hz frame in 48000 Hz stream");
   format_code(bad,42+i*stride,stride,0,0);
   check(playable(bad,varying),"inherit rate and depth");
  }
  bad=data;
  std::swap_ranges(bad.begin()+42+stride,bad.begin()+42+2*stride,bad.begin()+42+2*stride);
  check(rejected(bad),"reordered");
  bad=data;
  std::copy_n(bad.begin()+42,stride,bad.begin()+42+stride);
  check(rejected(bad),"repeated first");
  bad=data;
  std::copy_n(bad.begin()+42+stride,stride,bad.begin()+42+2*stride);
  check(rejected(bad),"repeated middle");
  bad=data;
  bad.erase(bad.begin()+42,bad.begin()+42+stride);
  check(rejected(bad),"missing first");
  bad=data;
  bad.erase(bad.begin()+42+stride,bad.begin()+42+2*stride);
  check(rejected(bad),"missing middle");
  bad=data;bad[42+2*stride-1]^=1;
  check(rejected(bad),"middle checksum");
  bad=data;bad.back()^=1;
  check(rejected(bad),"last checksum");
  for(int cut=1;cut<stride;++cut){
   bad=data;bad.resize(bad.size()-cut);
   check(rejected(bad),"incomplete last");
  }
 }
 std::cout<<"FLAC continuity passed="<<passed<<" failed="<<failed<<'\n';
 return failed?1:0;
}
