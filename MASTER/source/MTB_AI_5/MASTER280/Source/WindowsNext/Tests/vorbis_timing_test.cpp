#include "../Source/Core/audio_asset_importer.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

namespace {
using Bytes=std::vector<std::uint8_t>;
void write32(Bytes& b,unsigned i,std::uint32_t n){
 for(unsigned k=0;k<4;++k)b[i+k]=static_cast<std::uint8_t>(n>>(8*k));
}
// Repaginate the checked-in mono impulse recording without re-encoding.
// Its audio packets each use one lace. Every overlap spans 256 frames.
Bytes edited(const Bytes& source,int shift,int middle_error=0,int tail_error=0,bool omit=false){
 Bytes out(source.begin(),source.begin()+2620);
 auto append=[&](unsigned page,unsigned start,unsigned count,int position,bool last){
  Bytes data(source.begin()+page,source.begin()+page+27);
  write32(data,6,position);write32(data,18,last?4:start?3:2);write32(data,22,0);
  data[26]=static_cast<std::uint8_t>(count);
  auto payload=source.begin()+page+27+source[page+26];
  for(unsigned i=0;i<start;++i)payload+=source[page+27+i];
  unsigned bytes=0;
  for(unsigned i=0;i<count;++i){
   const auto length=source[page+27+start+i];
   data.push_back(length);bytes+=length;
  }
  data.insert(data.end(),payload,payload+bytes);
  std::uint32_t crc=0;
  for(auto v:data){
   crc^=std::uint32_t(v)<<24;
   for(unsigned j=0;j<8;++j)crc=(crc<<1)^((crc>>31)*0x04c11db7u);
  }
  write32(data,22,crc);out.insert(out.end(),data.begin(),data.end());
 };
 append(2620,0,2,256+shift,false);
 append(2620,2,omit?29:30,7936+shift+middle_error,false);
 append(4261,0,1,8079+shift+tail_error,true);
 return out;
}
}
int main(){
 using namespace mtb::audio;
 std::ifstream f(std::filesystem::path(__FILE__).parent_path()/"fixtures"/"import_pulses.ogg",std::ios::binary);
 Bytes data((std::istreambuf_iterator<char>(f)),{});
 if(data.size()!=4290||data[2646]!=32||data[4287]!=1)return 2;
 DecodedWav ref;
 if(!decode_ogg_vorbis(data,ref)||ref.samples.size()!=8079)return 3;
 int passed=0,failed=0;
 auto expect=[&](bool ok,const char* name,int shift){
  if(ok)++passed;else{++failed;std::cerr<<"FAIL "<<name<<" "<<shift<<"\n";}
 };
 for(int shift:{-256,-32,-1,0,1,5000}){
  auto valid=edited(data,shift);
  const auto skip=std::size_t(shift<0?-shift:0);
  const auto count=ref.samples.size()-skip;
  auto result=AudioAssetImporter::import_bytes("cut.ogg",valid,count);
  expect(result&&result.asset.metadata.frame_count==count&&
   std::equal(ref.samples.begin()+skip,ref.samples.end(),result.asset.decoded.samples.begin(),
              result.asset.decoded.samples.end()),"exact cut",shift);
  expect(!AudioAssetImporter::import_bytes("cut.ogg",valid,count-1),"sample cap",shift);
  for(auto& bad:{edited(data,shift,1),edited(data,shift,-1),edited(data,shift,0,200),
                 edited(data,shift,0,-200),edited(data,shift,0,0,true)}){
   DecodedWav prior;prior.samples={.125f};prior.format.sample_rate=16000;
   expect(!decode_ogg_vorbis(bad,prior)&&prior.samples==std::vector<float>{.125f}&&
     prior.format.sample_rate==16000&&!AudioAssetImporter::import_bytes("bad.oga",bad),"invalid timing",shift);
  }
 }
 std::cout<<"Vorbis timing passed="<<passed<<" failed="<<failed<<"\n";
 return failed!=0;
}
