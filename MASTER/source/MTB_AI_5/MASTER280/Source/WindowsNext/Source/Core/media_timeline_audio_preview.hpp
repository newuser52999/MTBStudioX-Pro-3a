#pragma once
#include "media_timeline_mixer_sink.hpp"
#include "wav_decoder.hpp"
#include "audio_preview_matrix.hpp"
#include <cmath>

namespace mtb::audio {
// Keep decoded PCM alive until all timeline voices have stopped.
// The caller owns the mixer and serializes access with rendering.
class MediaTimelineAudioPreview {
 std::unordered_map<std::uint64_t,DecodedWav> assets_;
 struct Stream {
  std::filesystem::path path;
  std::uint64_t duration_ms,last_update;
 };
 std::unordered_map<std::uint64_t,Stream> streams_;
 std::uint64_t update_id_=0,seek_revision_=0;
 sim_make::MediaTimelineAudioSync sync_;
 MediaTimelineMixerSink sink_;

 static AudioClipView view(const DecodedWav& clip){
  const auto channels=clip.format.channels;
  if(!channels||clip.samples.size()%channels)return {};
  return {clip.samples.data(),clip.samples.size()/channels,clip.format.sample_rate,channels};
 }
 std::uint64_t register_stream(std::uint64_t id,const std::filesystem::path& path){
  WavStreamDecoder info;
  if(!id||!info.open(path)||!sink_.register_wav(id,path))return 0;
  return info.duration_ms();
 }
public:
 explicit MediaTimelineAudioPreview(AudioMixer& mixer)
  :sink_(mixer,[this](std::uint64_t id,AudioClipView& out){
   const auto found=assets_.find(id);
   if(found==assets_.end())return false;
   out=view(found->second);
   return true;
  }){}
 MediaTimelineAudioPreview(const MediaTimelineAudioPreview&)=delete;
 MediaTimelineAudioPreview& operator=(const MediaTimelineAudioPreview&)=delete;
 ~MediaTimelineAudioPreview(){stop();}
 bool add_asset(std::uint64_t id,DecodedWav&& clip){
  if(!id||assets_.count(id))return false;
  const auto channels=clip.format.channels;
  if(channels<=2)return view(clip).valid()&&assets_.try_emplace(id,std::move(clip)).second;
  preview_detail::StereoMatrix matrix;
  if(!matrix.prepare(channels,clip.speaker_mask,clip.vorbis_order)||
     clip.samples.size()%channels||clip.samples.empty()||
     clip.format.sample_rate<8000||clip.format.sample_rate>192000)return false;
  for(float v:clip.samples)if(!std::isfinite(v))return false;

  // Compact only the preview's owned copy. Finish reading each source
  // frame before writing its stereo pair. No second PCM buffer is needed.
  auto& owned=assets_.try_emplace(id,std::move(clip)).first->second;
  auto& samples=owned.samples;
  std::size_t out=0;
  for(std::size_t start=0;start<samples.size();start+=channels){
   float left=0,right=0;
   for(unsigned c=0;c<channels;++c){
    const float value=std::clamp(samples[start+c],-1.f,1.f);
    left+=value*matrix.gains[c].left;
    right+=value*matrix.gains[c].right;
   }
   samples[out++]=std::clamp(left,-1.f,1.f);
   samples[out++]=std::clamp(right,-1.f,1.f);
  }
  samples.resize(out);
  owned.format.channels=2;
  owned.speaker_mask=3;
  owned.vorbis_order=false;
  return true;
 }
 bool add_stream(std::uint64_t id,const std::filesystem::path& path){
  const auto duration=register_stream(id,path);
  if(!duration)return false;
  streams_.insert_or_assign(id,Stream{path,duration,update_id_});
  return true;
 }
 std::size_t stream_count()const{return sink_.stream_count();}
 bool update(const sim_make::MediaTimelinePlayback& clock){
  const bool seek=clock.seek_revision()!=seek_revision_;
  seek_revision_=clock.seek_revision();
  ++update_id_;
  auto accept=[&](const sim_make::MediaTimelineClip& clip){
   const auto file=streams_.find(clip.asset_id);
   if(file!=streams_.end()){
    auto& stream=file->second;
    // A replacement at the same path can change both the cut boundary
    // and the queue format. Refresh once per recording on reactivation
    // or seek, even for overlapping layers. Never poll on steady ticks.
    if(stream.last_update!=update_id_){
     if(seek||stream.last_update!=update_id_-1)
      stream.duration_ms=register_stream(clip.asset_id,stream.path);
     stream.last_update=update_id_;
    }
    return clip.source_in_ms+clip.duration_ms<=stream.duration_ms;
   }
   const auto found=assets_.find(clip.asset_id);
   if(found==assets_.end())return true; // The sink reports unresolved assets.
   // Only saved projects establish a file-backed source. In-memory
   // auditions can supply a partial sample instead of the complete take.
   if(clock.timeline()->audio_root().empty())return true;
   const auto pcm=view(found->second);
   // The exclusive end must reach a populated millisecond. The last
   // millisecond may be partial. V9 bounds the end to 24 h at <=192 kHz.
   const auto end=clip.source_in_ms+clip.duration_ms;
   return pcm.frames>(end-1)*pcm.sample_rate/1000u;
  };
  auto extend=[&](const sim_make::MediaTimelineClip& clip){
   const auto end=clip.source_in_ms+clip.duration_ms;
   const auto stream=streams_.find(clip.asset_id);
   if(stream!=streams_.end())return end<=stream->second.duration_ms;
   const auto asset=assets_.find(clip.asset_id);
   if(asset==assets_.end())return false;
   const auto pcm=view(asset->second);
   return pcm.frames>(end-1)*pcm.sample_rate/1000u;
  };
  return sync_.update_contiguous(clock,sink_,accept,extend)&&sink_.healthy();
 }
 void stop()noexcept{++update_id_;sync_.stop_all(sink_);sink_.stop_all();}
 void reset()noexcept{stop();assets_.clear();streams_.clear();sink_.clear_recordings();}
};
}
