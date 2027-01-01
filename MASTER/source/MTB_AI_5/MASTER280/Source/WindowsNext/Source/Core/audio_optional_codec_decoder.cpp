#include "audio_optional_codec_decoder.hpp"
#define DR_FLAC_IMPLEMENTATION
#include "../ThirdParty/dr_flac.h"
#include "../ThirdParty/stb_vorbis.c"
#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <new>

namespace mtb::audio {
namespace {
bool valid_layout(unsigned channels,unsigned rate){
 return (channels==1||channels==2||channels==4||channels==6||channels==8)&&rate>=8000&&rate<=192000;
}

// At a native FLAC block boundary, distinguish normal EOF from a failed
// read of a final frame. dr_flac can read ahead into both cache levels.
// Container page offsets (Ogg FLAC) are not native FLAC frame offsets.
bool native_frame_pending(const drflac& decoder){
 if(decoder.container!=drflac_container_native)return false;
 const auto& input=decoder.memoryStream;
 const auto& bs=decoder.bs;
 const auto cached=bs.unalignedByteCount+DRFLAC_CACHE_L1_BITS_REMAINING(&bs)/8+
                   DRFLAC_CACHE_L2_LINES_REMAINING(&bs)*sizeof(bs.cacheL2[0]);
 if(cached>input.currentReadPos)return false;
 const auto pos=input.currentReadPos-cached;
 if(pos>=input.dataSize||input.data[pos]!=0xff)return false;
 return input.dataSize-pos==1||(input.data[pos+1]&0xfe)==0xf8;
}

// The pull decoder may treat a damaged or missing page as normal EOF. A file
// import must cover exactly one complete logical stream before committing PCM.
std::uint32_t ogg_u32(const std::uint8_t* p){
 return std::uint32_t(p[0])|(std::uint32_t(p[1])<<8)|
        (std::uint32_t(p[2])<<16)|(std::uint32_t(p[3])<<24);
}
// Xiph Vorbis I, appendix A. Granules count PCM frames per channel.
// Use the already parsed mode table, keeping only the current packet's
// first byte across page boundaries. No page or packet index is needed.
struct VorbisTiming {
 std::uint64_t frames=0,leading=0;
};
bool complete_vorbis_stream(const std::vector<std::uint8_t>& bytes,const stb_vorbis& decoder,
                            VorbisTiming& timing){
 const unsigned mode_mask=(1u<<ilog(decoder.mode_count-1))-1;
 unsigned headers=0,previous=0,advance=0;
 std::uint64_t packets=0,position=0,origin=0;
 std::uint8_t first=0;
 std::size_t offset=0;
 std::uint32_t serial=0,sequence=0;
 bool continued=false;
 while(offset<bytes.size()){
  const auto remaining=bytes.size()-offset;
  const auto* page=bytes.data()+offset;
  if(remaining<27||page[0]!='O'||page[1]!='g'||page[2]!='g'||page[3]!='S'||page[4]!=0)return false;
  const auto flags=page[5];
  if((flags&0xf8)||bool(flags&1)!=continued||bool(flags&2)!=(offset==0))return false;
  if(offset==0)serial=ogg_u32(page+14);
  if(ogg_u32(page+14)!=serial||ogg_u32(page+18)!=sequence)return false;
  ++sequence;
  const std::size_t segments=page[26];
  std::size_t size=27+segments;
  if(size>remaining)return false;
  for(std::size_t i=0;i<segments;++i)size+=page[27+i];
  if(size>remaining)return false;

  // stb_vorbis_open_memory has initialized the bundled Ogg CRC table.
  // The four checksum bytes count as zeros in the checksum itself.
  std::uint32_t crc=0;
  for(std::size_t i=0;i<size;++i)
   crc=crc32_update(crc,(i>=22&&i<26)?std::uint8_t{0}:page[i]);
  if(crc!=ogg_u32(page+22))return false;
  auto data=page+27+segments;
  bool complete=false;
  for(std::size_t i=0;i<segments;++i){
   const unsigned lace=page[27+i];
   if(!continued){
    if(!lace)return false;
    first=*data;
   }
   data+=lace;
   continued=lace==255;
   if(continued)continue;
   complete=true;
   if(headers<3){++headers;continue;}
   const unsigned mode=(first>>1)&mode_mask;
   if((first&1)||mode>=static_cast<unsigned>(decoder.mode_count))return false;
   const auto block=static_cast<unsigned>(decoder.blocksize[decoder.mode_config[mode].blockflag]);
   advance=previous?(previous+block)/4:0;
   previous=block;
   position+=advance;
   ++packets;
  }
  const auto granule=std::uint64_t(ogg_u32(page+6))|(std::uint64_t(ogg_u32(page+10))<<32);
  if(complete){
   if(granule>=(std::uint64_t{1}<<50))return false; // bundled decoder limit
   if(flags&4){
    // Only the last overlap may be shortened at the end.
    if(granule>position||position-granule>advance)return false;
    position=granule;
   }else if(packets==2){
    // A nonzero start must be signalled at the second packet boundary.
    // Positive origins are timestamps, negative starts trim initial PCM.
    if(granule<position)timing.leading=position-granule;
    else origin=granule-position;
    position=granule;
   }else if(granule!=position)return false;
  }
  offset+=size;
  if(flags&4){
   if(continued||offset!=bytes.size()||packets<2||position<=origin)return false;
   timing.frames=position-origin;
   return true;
  }
 }
 return false;
}
}
bool decode_flac(const std::vector<std::uint8_t>& bytes,DecodedWav& destination,std::size_t max_samples){
 if(bytes.empty()||!max_samples)return false;
 std::unique_ptr<drflac,decltype(&drflac_close)> decoder(
  drflac_open_memory(bytes.data(),bytes.size(),nullptr),&drflac_close);
 if(!decoder||!valid_layout(decoder->channels,decoder->sampleRate))return false;

 DecodedWav decoded;
 const auto channels=decoder->channels;
 const auto frame_limit=(std::min)(max_samples,decoded.samples.max_size())/channels;
 const auto declared=decoder->totalPCMFrameCount;
 if(!frame_limit||declared>frame_limit)return false;
 const auto limit=declared?static_cast<std::size_t>(declared):frame_limit;
 const auto max_values=limit*channels;
 decoded.format.sample_rate=decoder->sampleRate;decoded.format.channels=channels;
 decoded.format.frames_per_buffer=512;decoded.format.sample_format=SampleFormat::Float32;

 // STREAMINFO can omit the length. Grow only for PCM we actually receive.
 constexpr std::size_t chunk_frames=1024;
 std::array<float,chunk_frames*8> block;
 std::size_t frames=0;
 std::uint64_t block_index=0;
 unsigned first_block_size=0;
 bool variable=false;
 while(frames<limit){
  // A single read spanning multiple FLAC frames exposes only the last
  // header. Enter each new frame with one PCM sample per channel, then
  // drain that frame in bounded chunks before inspecting another header.
  const auto pending=decoder->currentFLACFrame.pcmFramesRemaining;
  const auto request=(std::min)({chunk_frames,limit-frames,pending?std::size_t(pending):std::size_t{1}});
  const bool expect_frame=!pending&&native_frame_pending(*decoder);
  const auto got=static_cast<std::size_t>(drflac_read_pcm_frames_f32(decoder.get(),request,block.data()));
  if(!got){
   if(pending||expect_frame)return false;
   break;
  }
  if(!pending||!block_index){
   const auto& header=decoder->currentFLACFrame.header;
   // The mixer has a single clock for the entire clip. dr_flac leaves
   // an inherited rate at zero but resolves inherited bit depth for us.
   if((header.sampleRate&&header.sampleRate!=decoder->sampleRate)||
      header.bitsPerSample!=decoder->bitsPerSample)return false;
   // Both numbering schemes start at zero. The second header distinguishes
   // a fixed block ordinal from a variable block's absolute PCM position.
   if(block_index==0)first_block_size=header.blockSizeInPCMFrames;
   if(block_index==1)variable=header.pcmFrameNumber!=0;
   if(variable){
    if(header.flacFrameNumber||header.pcmFrameNumber!=frames)return false;
   }else if(header.pcmFrameNumber||header.flacFrameNumber!=block_index||
            frames!=block_index*first_block_size||header.blockSizeInPCMFrames>first_block_size)return false;
   ++block_index;
  }
  const auto count=got*channels;
  for(std::size_t i=0;i<count;++i){
   if(!std::isfinite(block[i]))return false;
   block[i]=std::clamp(block[i],-1.0f,1.0f);
  }
  const auto needed=decoded.samples.size()+count;
  const auto capacity=decoded.samples.capacity();
  if(needed>capacity){
   const auto grown=capacity>max_values/2?max_values:2*capacity;
   try{decoded.samples.reserve((std::max)(needed,grown));}
   catch(const std::bad_alloc&){return false;}
  }
  decoded.samples.insert(decoded.samples.end(),block.data(),block.data()+count);
  frames+=got;
  if(got<request)break;
 }
 if(!frames||(declared&&frames!=declared))return false;
 // Distinguish an exact fit from a false short declaration or an over-budget stream.
 if(frames==limit&&(native_frame_pending(*decoder)||
    drflac_read_pcm_frames_f32(decoder.get(),1,block.data())))return false;
 destination=std::move(decoded);return true;
}
bool decode_ogg_vorbis(const std::vector<std::uint8_t>& bytes,DecodedWav& destination,std::size_t max_samples){
 if(bytes.empty()||!max_samples||bytes.size()>static_cast<std::size_t>(std::numeric_limits<int>::max()))return false;
 int error=0;
 std::unique_ptr<stb_vorbis,decltype(&stb_vorbis_close)> decoder(
  stb_vorbis_open_memory(bytes.data(),static_cast<int>(bytes.size()),&error,nullptr),&stb_vorbis_close);
 VorbisTiming timing;
 if(!decoder||!complete_vorbis_stream(bytes,*decoder,timing))return false;
 const auto info=stb_vorbis_get_info(decoder.get());
 if(!valid_layout(static_cast<unsigned>(info.channels),static_cast<unsigned>(info.sample_rate)))return false;
 DecodedWav decoded;decoded.vorbis_order=true;
 decoded.format.sample_rate=static_cast<unsigned>(info.sample_rate);
 decoded.format.channels=static_cast<unsigned>(info.channels);decoded.format.frames_per_buffer=512;
 decoded.format.sample_format=SampleFormat::Float32;
 const auto channels=decoded.format.channels;
 if(timing.frames>(std::min)(max_samples,decoded.samples.max_size())/channels)return false;
 // The interleaved helper caps playback at the final absolute granule.
 // For a negative start that cuts the tail instead of the head. Pull
 // complete overlap frames and discard only the marked leading samples.
 std::uint64_t remaining=timing.frames;
 for(;;){
  float** pcm=nullptr;
  const int frames=stb_vorbis_get_frame_float(decoder.get(),nullptr,&pcm);
  if(!frames)break;
  if(frames<0||!pcm)return false;
  const auto skip=(std::min)(timing.leading,static_cast<std::uint64_t>(frames));
  timing.leading-=skip;
  const auto count=static_cast<std::size_t>(frames-skip);
  if(count>remaining)return false;
  remaining-=count;
  const auto base=decoded.samples.size();
  try{decoded.samples.resize(base+count*channels);}
  catch(const std::bad_alloc&){return false;}
  for(std::size_t i=0;i<count;++i)for(unsigned c=0;c<channels;++c){
   const float value=pcm[c][i+skip];
   if(!std::isfinite(value))return false;
   decoded.samples[base+i*channels+c]=std::clamp(value,-1.f,1.f);
  }
 }
 if(stb_vorbis_get_error(decoder.get())!=VORBIS__no_error||remaining||timing.leading)return false;
 destination=std::move(decoded);return true;
}
} // namespace mtb::audio
