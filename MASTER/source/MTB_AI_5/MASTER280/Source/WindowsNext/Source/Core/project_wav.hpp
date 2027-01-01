#pragma once
#include "project_wav_name.hpp"
#include "wav_stream_decoder.hpp"
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include "media_timeline.hpp"
#include <unordered_map>

namespace mtb::audio {
// A recording can appear in multiple trimmed clips. Validate against the
// furthest required source position, independent of its timeline placement.
// Older projects may have no hash, so a matching filename alone is insufficient.
class TimelineWavRanges {
 std::unordered_map<std::uint64_t,std::uint64_t> ends_;
public:
 explicit TimelineWavRanges(const sim_make::MediaTimeline& timeline)
 {
  constexpr std::uint64_t limit =
      (std::numeric_limits<std::uint64_t>::max)();

  for (const auto& clip : timeline.clips()) {
   if (clip.kind != sim_make::MediaClipKind::Audio ||
       clip.asset_id == 0 ||
       clip.duration_ms == 0) {
    continue;
   }

   if (clip.source_in_ms > limit - clip.duration_ms) {
    continue;
   }

   const std::uint64_t end =
       clip.source_in_ms + clip.duration_ms;

   const auto [it, inserted] =
       ends_.try_emplace(clip.asset_id, end);

   if (!inserted) {
    it->second = (std::max)(it->second, end);
   }
  }
 }
 std::uint64_t required_ms(const sim_make::AssetRecord& record)const{
  if(!project_wav(record))return 0;
  const auto it=ends_.find(record.id);
  return it==ends_.end()?0:it->second;
 }
};
inline bool covers_wav_range(const std::filesystem::path& path,std::uint64_t required_ms){
 if(!required_ms)return true;
 WavStreamDecoder decoder;
 if(!decoder.open(path)||decoder.duration_ms()<required_ms)return false;
 // Integer PCM has no invalid sample patterns. Float WAV headers alone
 // cannot tell whether a recording will stop partway through playback.
 // Use the same exclusive end and finite-sample checks as the player.
 if(!decoder.floating_point())return true;
 if(!decoder.select_ms(0,required_ms))return false;
 AudioStreamBuffer scratch(2048,decoder.channels());
 while(!decoder.finished()){
  if(!decoder.pump(scratch))return false;
  scratch.reset();
 }
 return !decoder.failed();
}

// Only a file the bounded decoder can actually play is eligible for the
// larger RIFF limit. Event banks retain their existing in-memory size cap.
inline bool project_size_ok(const sim_make::AssetRecord& record,
                            const std::filesystem::path& path,std::uintmax_t size){
 if(size<=128ull*1024*1024)return true;
 if(!project_wav(record)||size>0xffffffffull+8)return false;
 WavStreamDecoder decoder;
 return decoder.open(path)&&decoder.duration_ms()<=86400000;
}

inline bool project_png_background(const sim_make::AssetRecord& record){
 const auto& name=record.relative_source;
 if(record.kind!=sim_make::AssetKind::Background||name.size()<4)return false;
 const auto* ext=name.data()+name.size()-4;
 return ext[0]=='.'&&(ext[1]=='p'||ext[1]=='P')&&(ext[2]=='n'||ext[2]=='N')&&(ext[3]=='g'||ext[3]=='G');
}

inline bool matches_project_hash(const sim_make::AssetRecord& record,const std::string& actual){
 if(record.content_hash==actual)return true;
 // Browser imports can store decimal FNV for WAV audio and PNG backgrounds.
 // Derive that spelling from the recomputed digest, preserving exact comparison.
 if((!project_wav(record)&&!project_png_background(record))||
    actual.size()!=24||actual.compare(0,8,"fnv1a64:")!=0)return false;
 std::uint64_t hash=0;
 const auto parsed=std::from_chars(actual.data()+8,actual.data()+actual.size(),hash,16);
 return parsed.ec==std::errc{}&&parsed.ptr==actual.data()+actual.size()&&
        record.content_hash=="fnv1a64:"+std::to_string(hash);
}
}
