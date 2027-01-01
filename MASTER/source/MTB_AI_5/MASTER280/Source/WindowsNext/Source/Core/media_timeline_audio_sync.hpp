#pragma once
#include "media_timeline_playback.hpp"
#include <cstdint>
#include <map>
#include <tuple>
#include <utility>
#include <unordered_map>
#include <vector>

namespace mtb::sim_make {
struct MediaAudioCommand {
 std::uint64_t clip_id=0,asset_id=0,source_position_ms=0,source_end_ms=0;
};
class MediaAudioSink {
public:
 virtual ~MediaAudioSink()=default;
 virtual bool start(const MediaAudioCommand& command)=0;
 virtual bool seek(std::uint64_t clip_id,std::uint64_t source_position_ms)=0;
 virtual bool behind(std::uint64_t,std::uint64_t)const{return false;}
 virtual void stop(std::uint64_t clip_id)noexcept=0;
};
// Bridges the shared playhead to an audio backend. It schedules only audio
// clips and keeps source time aligned after seeks and timeline jumps.
class MediaTimelineAudioSync {
 std::unordered_map<std::uint64_t,MediaAudioCommand> active_;
 std::uint64_t last_timeline_position_ms_=0;
 std::uint64_t last_seek_revision_=0;
public:
 bool update(const MediaTimelinePlayback& playback,MediaAudioSink& sink){
  std::unordered_map<std::uint64_t,MediaAudioCommand> desired;
  const auto timeline_position=playback.position_ms();
  if(playback.playing()){
   for(const auto* clip:playback.active_clips()){
    if(!clip||clip->kind!=MediaClipKind::Audio||!clip->asset_id)continue;
    desired.emplace(clip->id,MediaAudioCommand{clip->id,clip->asset_id,clip->source_in_ms+(timeline_position-clip->start_ms),clip->source_in_ms+clip->duration_ms});
   }
  }
  return reconcile(playback,sink,desired,true);
 }
 // A mixer block can straddle several edits before the next UI update.
 // Only the preview opts in. Other sinks still receive per-clip commands.
 template<class Accept,class Extend>
 bool update_contiguous(const MediaTimelinePlayback& playback,MediaAudioSink& sink,
                        Accept accept,Extend extend){
  std::unordered_map<std::uint64_t,MediaAudioCommand> desired;
  const auto pos=playback.position_ms();
  bool ok=true;
  if(playback.playing()&&playback.timeline()){
   struct Run {const MediaTimelineClip* first=nullptr;const MediaTimelineClip* last=nullptr;};
   std::unordered_map<std::uint64_t,Run> tracks;
   // Only tracks sounding now can contribute a run. A long edit may
   // contain many thousands of inactive tracks, including future ones.
   for(const auto* clip:playback.active_clips())
    if(clip->kind==MediaClipKind::Audio&&clip->asset_id)tracks.try_emplace(clip->track_id);
   if(tracks.empty())return reconcile(playback,sink,desired,ok);
   auto emit=[&](const Run& run){
    if(!run.first||pos<run.first->start_ms||pos>=run.last->end_ms())return;
    const auto& first=*run.first;
    desired.emplace(first.id,MediaAudioCommand{first.id,first.asset_id,
        first.source_in_ms+(pos-first.start_ms),run.last->source_in_ms+run.last->duration_ms});
   };
   // Keep the common single layer inline. Another take on the same
   // track may sort between two pieces of a continuous recording.
   // Match each endpoint once, even when two layers have identical cuts.
   using Endpoint=std::tuple<std::uint64_t,std::uint64_t,std::uint64_t,std::uint64_t>;
   std::multimap<Endpoint,Run> pending;
   for(const auto& clip:playback.timeline()->clips()){
    if(clip.kind!=MediaClipKind::Audio||!clip.asset_id)continue;
    auto it=tracks.size()==1?tracks.begin():tracks.find(clip.track_id);
    if(it==tracks.end()||it->first!=clip.track_id)continue;
    if(pos>=clip.start_ms&&pos<clip.end_ms()&&!accept(clip)){
     ok=false;continue;
    }
    // Equal start times can still supply another matching continuation.
    while(!pending.empty()&&std::get<0>(pending.begin()->first)<clip.start_ms){
     emit(pending.begin()->second);
     pending.erase(pending.begin());
    }
    auto& run=it->second;
    if(run.last&&run.last->asset_id==clip.asset_id&&run.last->end_ms()==clip.start_ms&&
       run.last->source_in_ms+run.last->duration_ms==clip.source_in_ms&&extend(clip)){
     run.last=&clip;
     continue;
    }
    // A matched layer frees exactly one endpoint. Reuse its node for
    // the displaced run instead of allocating once per interleaved cut.
    const auto* first=&clip;
    typename decltype(pending)::node_type spare;
    if(!pending.empty()){
     auto match=pending.find(Endpoint{clip.start_ms,clip.track_id,clip.asset_id,clip.source_in_ms});
     if(match!=pending.end()&&extend(clip)){
      first=match->second.first;
      spare=pending.extract(match);
     }
    }
    if(run.last&&run.last->end_ms()>=clip.start_ms){
     const auto& end=*run.last;
     const Endpoint key{end.end_ms(),end.track_id,end.asset_id,end.source_in_ms+end.duration_ms};
     if(spare.empty())pending.emplace(key,run);
     else{
      spare.key()=key;
      spare.mapped()=run;
      pending.insert(std::move(spare));
     }
    }else emit(run);
    run={first,&clip};
   }
   for(const auto& entry:pending)emit(entry.second);
   for(const auto& entry:tracks)emit(entry.second);
  }
  return reconcile(playback,sink,desired,ok);
 }
private:
 bool reconcile(const MediaTimelinePlayback& playback,MediaAudioSink& sink,
                const std::unordered_map<std::uint64_t,MediaAudioCommand>& desired,bool ok){
  const auto timeline_position=playback.position_ms();
  const bool discontinuity=playback.seek_revision()!=last_seek_revision_;
  for(const auto& item:active_){
   if(desired.find(item.first)==desired.end())sink.stop(item.first);
  }
  std::unordered_map<std::uint64_t,MediaAudioCommand> next_active;
  for(const auto& item:desired){
   auto found=active_.find(item.first);
   if(found==active_.end()||found->second.asset_id!=item.second.asset_id||
      found->second.source_end_ms!=item.second.source_end_ms){
    if(found!=active_.end())sink.stop(item.first);
    if(!sink.start(item.second)){ok=false;continue;}
    next_active.emplace(item.first,item.second);
   }else{
    const auto elapsed=timeline_position>=last_timeline_position_ms_?timeline_position-last_timeline_position_ms_:0;
    const auto expected=found->second.source_position_ms+elapsed;
    if((discontinuity||expected!=item.second.source_position_ms||
        sink.behind(item.first,item.second.source_position_ms))&&!sink.seek(item.first,item.second.source_position_ms)){
     // A failed seek may have destroyed the voice. Restart at the next playhead update.
     sink.stop(item.first);ok=false;
    }else next_active.emplace(item.first,item.second);
   }
  }
  active_=std::move(next_active);
  last_timeline_position_ms_=timeline_position;
  last_seek_revision_=playback.seek_revision();
  return ok;
 }
public:
 void stop_all(MediaAudioSink& sink)noexcept{
  for(const auto& item:active_)sink.stop(item.first);
  active_.clear();last_timeline_position_ms_=0;last_seek_revision_=0;
 }
 std::size_t active_count()const{return active_.size();}
};
} // namespace mtb::sim_make
