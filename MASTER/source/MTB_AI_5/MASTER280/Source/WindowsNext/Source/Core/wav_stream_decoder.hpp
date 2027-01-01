#pragma once
#include "wav_chunk_rules.hpp"
#include "audio_stream_buffer.hpp"
#include <algorithm>
#include "audio_preview_matrix.hpp"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

namespace mtb::audio {
class WavStreamDecoder {
 std::ifstream file_;
 std::uint64_t data_remaining_=0,data_offset_=0,total_frames_=0;
 std::uint16_t encoding_=0,bits_=0,channels_=0,block_align_=0;
 // File stride and seek positions always use the original channel count.
 preview_detail::StereoMatrix preview_;
 unsigned sample_rate_=0;
 std::size_t chunk_frames_=2048;
 std::vector<std::uint8_t> bytes_;
 std::vector<float> decoded_;
 bool opened_=false,finished_=false,failed_=false;
 static std::uint16_t u16(const std::uint8_t* p){return std::uint16_t(p[0])|(std::uint16_t(p[1])<<8);}
 static std::uint32_t u32(const std::uint8_t* p){return std::uint32_t(p[0])|(std::uint32_t(p[1])<<8)|(std::uint32_t(p[2])<<16)|(std::uint32_t(p[3])<<24);}
 static bool tag(const std::uint8_t* p,const char* s){return p[0]==s[0]&&p[1]==s[1]&&p[2]==s[2]&&p[3]==s[3];}
 float decode_sample(const std::uint8_t* p)const{
  if(encoding_==3){float v=0;std::memcpy(&v,p,4);return v;}
  if(bits_==8)return (float(int(p[0])-128))/128.0f;
  if(bits_==16)return float(static_cast<std::int16_t>(u16(p)))/32768.0f;
  if(bits_==24){std::int32_t v=std::int32_t(p[0])|(std::int32_t(p[1])<<8)|(std::int32_t(p[2])<<16);if(v&0x800000)v|=~0xffffff;return float(v)/8388608.0f;}
  return float(double(static_cast<std::int32_t>(u32(p)))/2147483648.0);
 }
public:
 explicit WavStreamDecoder(std::size_t chunk_frames=2048):chunk_frames_(std::max<std::size_t>(1,std::min<std::size_t>(chunk_frames,65536))){}
 bool open(const std::filesystem::path& path){
  close();file_.open(path,std::ios::binary);if(!file_)return false;
  std::uint8_t header[12]{};if(!file_.read(reinterpret_cast<char*>(header),12)||!tag(header,"RIFF")||!tag(header+8,"WAVE")){close();return false;}
  const std::uint64_t riff_end=std::uint64_t(u32(header+4))+8;
  // Seeking beyond EOF may succeed. Check physical length before accepting chunks.
  file_.seekg(0,std::ios::end);
  const std::streamoff length=file_.tellg();
  if(length<12||riff_end<12||riff_end>static_cast<std::uint64_t>(length)){close();return false;}
  file_.seekg(12,std::ios::beg);
  bool have_fmt=false,have_data=false;std::uint64_t data_offset=0;
  std::uint64_t pos=12;
  while(pos<riff_end){
   if(riff_end-pos<8){close();return false;}
   std::uint8_t chunk[8]{};if(!file_.read(reinterpret_cast<char*>(chunk),8)){close();return false;}
   const auto size=std::uint64_t(u32(chunk+4));const auto begin=pos+8;
   if(begin+size>riff_end){close();return false;}
   if(tag(chunk,"fmt ")){
    if(size<16||have_fmt){close();return false;}
    // Read the fixed fields only. Skip private extension bytes in the
    // same bounded seek used for all other chunks.
    std::uint8_t fmt[40]{};
    const auto count=(std::min<std::uint64_t>)(size,sizeof fmt);
    if(!file_.read(reinterpret_cast<char*>(fmt),static_cast<std::streamsize>(count))){close();return false;}
    encoding_=u16(fmt);channels_=u16(fmt+2);sample_rate_=u32(fmt+4);
    block_align_=u16(fmt+12);bits_=u16(fmt+14);
    if(!wav_detail::resolve_encoding(fmt,size,encoding_)){close();return false;}
    if(!preview_.prepare(channels_,u16(fmt)==0xfffe?u32(fmt+20):0)){close();return false;}
    have_fmt=true;
   }else if(tag(chunk,"data")){
    if(have_data){close();return false;}
    data_offset=begin;data_remaining_=size;have_data=true;
   }
   const auto next=wav_detail::next_chunk(begin+size,size,riff_end,tag(chunk,"data"));
   if(next>riff_end){close();return false;}
   pos=next;
   if(!file_.seekg(static_cast<std::streamoff>(pos))){close();return false;}
  }
  if(!have_fmt||!have_data||sample_rate_<8000||sample_rate_>192000||
     !((encoding_==1&&(bits_==8||bits_==16||bits_==24||bits_==32))||(encoding_==3&&bits_==32))||
     block_align_!=channels_*(bits_/8)||block_align_==0||data_remaining_%block_align_){close();return false;}
  const auto bytes_per_sample=bits_/8;
  if(bytes_per_sample==0||data_remaining_/block_align_==0){close();return false;}
  bytes_.resize(chunk_frames_*block_align_);decoded_.resize(chunk_frames_*channels());
  file_.clear();file_.seekg(static_cast<std::streamoff>(data_offset));
  if(!file_){close();return false;}
  data_offset_=data_offset;
  total_frames_=data_remaining_/block_align_;
  opened_=true;finished_=false;return true;
 }
 std::uint64_t frames()const{return total_frames_;}
 std::uint64_t duration_ms()const{return sample_rate_?(total_frames_*1000+sample_rate_-1)/sample_rate_:0;}
 bool failed()const{return failed_;}
 bool floating_point()const{return encoding_==3;}
 // Absolute, sample-accurate positioning. Bound the last decode chunk to the
 // exclusive end of a trimmed region even between timeline clock updates.
 bool select_ms(std::uint64_t start,std::uint64_t end=0){
  if(!opened_||start>=duration_ms()||(end&&end<=start))return false;
  const auto first=start*sample_rate_/1000;
  const auto last=!end||end>=duration_ms()?total_frames_:end*sample_rate_/1000;
  file_.clear();
  file_.seekg(static_cast<std::streamoff>(data_offset_+first*block_align_));
  if(!file_)return false;
  data_remaining_=(last-first)*block_align_;
  failed_=finished_=false;
  return true;
 }
 unsigned sample_rate()const{return sample_rate_;}
 // Output format of the mono/stereo stream queue. Import keeps all source channels.
 unsigned channels()const{return channels_>2?2u:channels_;}
 bool opened()const{return opened_;}
 bool finished()const{return finished_;}
 // Call from a background worker; never from the real-time audio render thread.
 std::size_t pump(AudioStreamBuffer& destination){
  if(!opened_||finished_||!destination.valid()||destination.finished()||destination.channels()!=channels())return 0;
  const auto frames=std::min({chunk_frames_,destination.free_frames(),static_cast<std::size_t>(data_remaining_/block_align_)});
  if(!frames)return 0;
  const auto byte_count=frames*block_align_;
  if(!file_.read(reinterpret_cast<char*>(bytes_.data()),static_cast<std::streamsize>(byte_count))){failed_=finished_=true;destination.finish();return 0;}
  const auto bytes_per_sample=bits_/8;
  const auto* p=bytes_.data();
  for(std::size_t frame=0;frame<frames;++frame){
   float left=0,right=0;
   for(unsigned c=0;c<channels_;++c,p+=bytes_per_sample){
    const float sample=decode_sample(p);
    if(!std::isfinite(sample)){failed_=finished_=true;destination.finish();return 0;}
    const float value=std::clamp(sample,-1.0f,1.0f);
    if(channels_<=2)decoded_[frame*channels_+c]=value;
    else{
     left+=value*preview_.gains[c].left;
     right+=value*preview_.gains[c].right;
    }
   }
   if(channels_>2){decoded_[2*frame]=left;decoded_[2*frame+1]=right;}
  }
  const auto pushed=destination.push(decoded_.data(),frames);
  data_remaining_-=pushed*block_align_;
  if(data_remaining_==0){finished_=true;destination.finish();}
  return pushed;
 }
 void close(){
  if(file_.is_open())file_.close();
  total_frames_=data_offset_=0;failed_=false;
  data_remaining_=0;encoding_=bits_=channels_=block_align_=0;sample_rate_=0;opened_=false;finished_=false;
  bytes_.clear();decoded_.clear();
 }
};
} // namespace mtb::audio
