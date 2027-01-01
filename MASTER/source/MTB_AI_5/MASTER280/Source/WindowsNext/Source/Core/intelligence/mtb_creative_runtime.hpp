// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#pragma once
#include "../mtb_shared_pool.hpp"
#include "mtb_weight_store.hpp"
#include "mtb_creative_assets.hpp"
#include "mtb_shape_v3.hpp"
#include "mtb_character_v1.hpp"
#include "mtb_prompt_v1.hpp"
#include "mtb_specialist_store.hpp"
#include "mtb_character_pose.hpp"
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
namespace mtb::ai::creative {
struct Command{bool ok=false;std::string text;};
class Runtime{
 struct State{weights::Store store;specialists::Runtime specialists;std::mutex mutex;Bank active=creative_weights;std::uint64_t rev=1;};
 std::shared_ptr<State> state_=mtb::memory::creative_model<State>();
friend class ::mtb::ai::weights::Store;
public:
 bool bind_weights(const std::filesystem::path& root){return state_->store.bind(*this,root,"creative-v2.bin")&&state_->specialists.bind_weights(root);}
 std::string weight_status()const{return state_->store.status();}

 Bank snapshot()const{std::lock_guard<std::mutex> lock(state_->mutex);return state_->active;}
 auto revision()const{std::lock_guard<std::mutex> lock(state_->mutex);return state_->rev;}
 Report retrain(bool consent){
  if(!consent)return {};
  Report report{};
  if(!state_->store.update(*this,[&](Runtime& trial){
    report=trial.retrain_memory(true);
    return report.accepted;
  }))return {};
  return report;
 }
private:
 Report retrain_memory(bool consent){
  if(!consent)return {};Bank candidate{};auto r=train(candidate);if(!r.accepted)return r;
  std::lock_guard<std::mutex> lock(state_->mutex);bool changed=false;
  for(std::size_t i=0;i<heads;++i){const auto prior=validate(static_cast<Head>(i),state_->active[i]);
   if(r.metrics[i].max_error<=prior.max_error&&r.metrics[i].rmse<=prior.rmse){
    if(candidate[i].q!=state_->active[i].q||candidate[i].scale!=state_->active[i].scale){state_->active[i]=candidate[i];changed=true;}
   }else r.metrics[i]=prior;
  }if(changed)++state_->rev;return r;
 }
public:
 Material material_preview(MaterialKind k,std::size_t w,std::size_t h,double style,std::uint64_t seed,Mode mode=Mode::Native)const try {return material(snapshot(),k,w,h,style,seed,mode,true);}catch(const std::bad_alloc&){return {};}
 Cinematic cinematic_preview(std::size_t w,std::size_t h,std::size_t n,unsigned fps,double style,double orbit,Mode mode=Mode::Native)const try {auto b=snapshot();
  if(w>=8&&h>=8&&w<=256&&h<=256&&n<=48&&(n+4)<=generators::output_budget/(17*w*h))
   return cinematic_quality(b,w,h,n,fps,style,orbit,mode,true);
  return cinematic(b,w,h,n,fps,style,orbit,mode);}catch(const std::bad_alloc&){return {};}
 Stage stage_preview(std::size_t w,std::size_t h,double difficulty,std::uint64_t seed,Mode mode=Mode::Native)const try {return stage(snapshot(),w,h,difficulty,seed,mode,true);}catch(const std::bad_alloc&){return {};}
 Sound sound_preview(SoundKind k,unsigned rate,double sec,double intensity,double pan,double distance,double occlusion,std::uint64_t seed,Mode mode=Mode::Native)const try {
  return sound(snapshot(),k,rate,sec,intensity,pan,distance,occlusion,seed,mode);}catch(const std::bad_alloc&){return {};}
 Mesh mesh_preview(ShapeKind k,unsigned r,unsigned s,double style,std::uint64_t seed,Mode mode=Mode::Native)const try {return mesh(snapshot(),k,r,s,style,seed,mode,true);}catch(const std::bad_alloc&){return {};}
 // All eight fitted specialists share a verified persistent bank, separate from legacy Creative V2.
 specialists::Runtime& specialist_runtime(){return state_->specialists;}
 const specialists::Runtime& specialist_runtime()const{return state_->specialists;}
 shape_v3::Asset mesh_preview(const std::vector<std::uint8_t>& alpha,unsigned size,unsigned rings,unsigned segments,Mode mode=Mode::Native)const try {
  const auto b=state_->specialists.snapshot();return shape_v3::generate(alpha,size,rings,segments,mode,b.shape_s,b.shape_q);
 }catch(const std::bad_alloc&){return {};}
 shape_v3::OrthogonalAsset orthogonal_shape_preview(const std::vector<std::uint8_t>& front,const std::vector<std::uint8_t>& side,unsigned size,unsigned rings,unsigned segments,Mode mode=Mode::Native)const try {
  const auto b=state_->specialists.snapshot();return shape_v3::generate_orthogonal(front,side,size,rings,segments,mode,b.shape_s,b.shape_q);
 }catch(const std::bad_alloc&){return {};}
 character_v1::Surface character_surface_preview(const Input& proportions,unsigned resolution,Mode mode=Mode::Native)const try {
  return character_v1::build_surface(character_preview(proportions,24,32,mode),resolution);
 }catch(const std::bad_alloc&){return {};}
 character_v1::PosePreview character_pose_preview(const Input& proportions,unsigned resolution,double bend,Mode mode=Mode::Native)const try {
  if(!valid(bend))return {};return character_v1::bend_preview(character_surface_preview(proportions,resolution,mode),bend);
 }catch(const std::bad_alloc&){return {};}
 character_v1::Asset character_preview(const Input& proportions,unsigned rings,unsigned segments,Mode mode=Mode::Native)const try {
  const auto b=state_->specialists.snapshot();return character_v1::generate(proportions,rings,segments,mode,b.character_s,b.character_q);
 }catch(const std::bad_alloc&){return {};}
 prompt_v1::Result prompt_preview(prompt_v1::Family family,std::string_view text,std::uint64_t seed,Mode mode=Mode::Native)const try {
  const auto b=state_->specialists.snapshot();return prompt_v1::generate(snapshot(),family,text,seed,mode,b.prompt_s,b.prompt_q);
 }catch(const std::bad_alloc&){return {};}
 using Checkpoint=std::vector<std::uint8_t>;
 static_assert(sizeof(double)==8&&std::numeric_limits<double>::is_iec559,"binary64 required");
 static constexpr std::size_t checkpoint_bytes=8+heads*(8+2*terms)+8;
 Checkpoint export_checkpoint()const{
  const auto bank=snapshot();Checkpoint data{'M','T','B','C','R','E',2,0};data.reserve(checkpoint_bytes);
  const auto put=[&](std::uint64_t x,unsigned n){for(unsigned i=0;i<n;++i)data.push_back(static_cast<std::uint8_t>(x>>(8*i)));};
  for(const auto& m:bank){std::uint64_t b=0;std::memcpy(&b,&m.scale,8);put(b,8);for(auto v:m.q)put(static_cast<std::uint16_t>(v),2);}
  put(generators::Runtime::checksum(data,data.size()),8);return data;
 }
 bool import_checkpoint(const Checkpoint& in,bool consent){
  if(!consent || in.size()!=checkpoint_bytes)return false;
  return state_->store.update(*this,[&](Runtime& trial){return trial.import_memory(in,true);});
 }
private:
 bool import_memory(const Checkpoint& in,bool consent){
  constexpr std::array<std::uint8_t,8> magic{'M','T','B','C','R','E',2,0};
  if(!consent||in.size()!=checkpoint_bytes||!std::equal(magic.begin(),magic.end(),in.begin()))return false;
  std::size_t pos=8;const auto get=[&](unsigned n){std::uint64_t v=0;for(unsigned i=0;i<n;++i)v|=std::uint64_t(in[pos++])<<(8*i);return v;};
  Bank candidate{};for(auto& m:candidate){const auto b=get(8);std::memcpy(&m.scale,&b,8);if(!std::isfinite(m.scale)||m.scale<=0||m.scale>.001)return false;
   for(auto& q:m.q){auto u=get(2);const auto v=u>=32768?static_cast<int>(u)-65536:static_cast<int>(u);if(v==-32768)return false;q=static_cast<std::int16_t>(v);}}
  if(get(8)!=generators::Runtime::checksum(in,in.size()-8))return false;
  std::lock_guard<std::mutex> lock(state_->mutex);
  for(std::size_t i=0;i<heads;++i){const auto h=static_cast<Head>(i);const auto prior=validate(h,state_->active[i]),next=validate(h,candidate[i]);
   if(!acceptable(next)||next.max_error>prior.max_error||next.rmse>prior.rmse)return false;}
  bool changed=false;for(std::size_t i=0;i<heads;++i)changed|=candidate[i].q!=state_->active[i].q||candidate[i].scale!=state_->active[i].scale;
  if(changed){state_->active=candidate;++state_->rev;}return true;
 }
public:
 static bool is_command(std::string_view p){
  // Reserve the entire namespace even on malformed input. Never send it to a provider.
  const auto first=p.find_first_not_of(" \t\r\n\v\f");
  if(first==std::string_view::npos)return false;
  p.remove_prefix(first);
  constexpr std::string_view tag="/mtb-creative";
  if(p.size()<tag.size())return false;
  for(std::size_t i=0;i<tag.size();++i){
   const char ch=p[i];
   if((ch>='A'&&ch<='Z'?ch+('a'-'A'):ch)!=tag[i])return false;
  }
  return true;
 }
 Command command(const std::string& p){
  if(p=="/mtb-creative"||p=="/mtb-creative status")return {true,"MTB Creative V2: material maps, depth cinematic, connected multiroom stage, original stereo SFX and UV/LOD meshes; 12 new heads, "+std::to_string(sizeof(Bank))+" bytes. Local teacher active. Use /mtb-creative train or /mtb-creative export."+weight_status()};
  if(p=="/mtb-creative character-status")return {true,"MTB Character V1: 2928-byte original proportion specialist; reusable rigid-part character blockout, existing skeleton and unit-mesh LOD; character-surface rest export and character-pose HEIGHT BUILD STYLE RESOLUTION BEND (0..1 controls); offline."};
  if(p=="/mtb-creative six-status")return {true,"MTB Prompt V1: 8784-byte original six-family control bank; text3d, stage, asset, video, movie, music. Use /mtb-creative generate <family> <recipe> (or generate-native). Specify low/medium/high, soft/neutral/dramatic, calm/steady/energetic. Text3d needs block/rock/lathe; asset also needs stone/metal/wood/fabric. Bounded procedural previews, no arbitrary text-to-media."};
  if(p=="/mtb-creative 3d-status")return {true,"MTB Shape V3: 304-byte original silhouette specialist; native or verified-student mesh LOD; centered rotational shapes only; offline."};
  if(p=="/mtb-creative specialists-status")return {true,"MTB all-eight specialist bank: 12016-byte numeric payload; "+state_->specialists.status()+". Use /mtb-creative train-specialists to verify, refit and autosave."};
  if(p=="/mtb-creative train-specialists"){const bool ok=state_->specialists.retrain(true);return {ok,std::string(ok?"Eight specialists verified; ":"Specialist update rejected; ")+state_->specialists.status()};}
  if(p=="/mtb-creative train"){const auto r=retrain(true);return {r.accepted,std::string(r.accepted?"Creative V2: 33,324 held-out response checks passed.":"Creative V2 update failed; prior weights retained.")+weight_status()};}
  return {false,"MTB Creative V2: invalid command; use status, 3d-status, character-status, six-status, specialists-status, train-specialists, train, generate or export."};
 }
};
} // namespace mtb::ai::creative
