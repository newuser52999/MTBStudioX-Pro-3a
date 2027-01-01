// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#pragma once
#include "../mtb_shared_pool.hpp"
#include "mtb_weight_store.hpp"
#include "mtb_learning_weights.hpp"
#include <iomanip>
#include <locale>
#include <memory>
#include <cstring>

namespace mtb::ai::learning_core {
// Copies of LocalAiRuntime share this small bank, including the Local AI
// panel's worker snapshot. No background training or provider calls.
struct CommandResult{bool ok=false;std::string text;};
class Runtime {
 struct State {
  weights::Store store;std::mutex mutex;
  Bank bank=shipped_weights;
  std::uint64_t revision=1;
 };
 std::shared_ptr<State> state_=mtb::memory::creative_model<State>();
friend class ::mtb::ai::weights::Store;
public:
 bool bind_weights(const std::filesystem::path& root){return state_->store.bind(*this,root,"learning-v1.bin");}
 std::string weight_status()const{return state_->store.status();}

 std::uint64_t revision()const{std::lock_guard<std::mutex> l(state_->mutex);return state_->revision;}
 Result query(Module m,const Input& x,bool approximate=false,double tolerance=strict_tolerance,
              bool authorized_reference=false)const{
  if(m==Module::ReferenceAnalysis&&!authorized_reference)return {};
  std::lock_guard<std::mutex> l(state_->mutex);
  return evaluate(state_->bank,m,x,approximate,tolerance);
 }
 TrainingReport retrain(bool consent,const std::vector<Lesson>& lessons={}){
  if(!consent)return {};
  TrainingReport report{};
  if(!state_->store.update(*this,[&](Runtime& trial){
    report=trial.retrain_memory(true,lessons);
    return report.installed;
  }))return {};
  return report;
 }
private:
 TrainingReport retrain_memory(bool consent,const std::vector<Lesson>& lessons={}){
  if(!consent)return {};
  Bank candidate{};auto report=fit(candidate,lessons);
  if(!report.installed)return report;
  std::lock_guard<std::mutex> l(state_->mutex);
  // Never regress either metric in the active model. Refitting can be a no-op.
  bool changed=false;
  for(std::size_t i=0;i<modules;++i){
   const auto prior=validate(static_cast<Module>(i),state_->bank[i]);
   const auto& next=report.metrics[i];
   if(next.max_error<=prior.max_error&&next.rmse<=prior.rmse){
    if(candidate[i].coefficients!=state_->bank[i].coefficients||candidate[i].scale!=state_->bank[i].scale){
     state_->bank[i]=candidate[i];changed=true;
    }
   }else report.metrics[i]=prior;
  }
  if(changed)++state_->revision;
  return report;
 }
public:
 // Portable local checkpoint; also used by the local profile store.
 // Version 1: magic(version), IEEE-754 scale, signed 16-bit coefficients,
 // and FNV-1a corruption checksum. No training text or private assets exported.
 static constexpr std::size_t checkpoint_bytes=8+modules*(8+2*terms)+8;
 static_assert(sizeof(double)==8&&std::numeric_limits<double>::is_iec559,"binary64 required");
 using Checkpoint=std::vector<std::uint8_t>;
 static std::uint64_t checksum(const Checkpoint& bytes,std::size_t n){
  std::uint64_t h=14695981039346656037ull;
  for(std::size_t i=0;i<n;++i){h^=bytes[i];h*=1099511628211ull;}return h;
 }
 Checkpoint export_checkpoint()const{
  std::lock_guard<std::mutex> l(state_->mutex);Checkpoint out{'M','T','B','L','R','N',1,0};
  out.reserve(checkpoint_bytes);
  const auto put=[&](std::uint64_t value,unsigned n){for(unsigned i=0;i<n;++i)out.push_back(static_cast<std::uint8_t>(value>>(8*i)));};
  for(const auto& w:state_->bank){std::uint64_t bits=0;std::memcpy(&bits,&w.scale,8);put(bits,8);
   for(auto c:w.coefficients)put(static_cast<std::uint16_t>(c),2);}
  put(checksum(out,out.size()),8);return out;
 }
 bool import_checkpoint(const Checkpoint& bytes,bool consent){
  if(!consent || bytes.size()!=checkpoint_bytes)return false;
  return state_->store.update(*this,[&](Runtime& trial){return trial.import_memory(bytes,true);});
 }
private:
 bool import_memory(const Checkpoint& bytes,bool consent){
  if(!consent||bytes.size()!=checkpoint_bytes||!std::equal(bytes.begin(),bytes.begin()+8,
     std::array<std::uint8_t,8>{'M','T','B','L','R','N',1,0}.begin()))return false;
  std::size_t pos=8;
  const auto get=[&](unsigned n){std::uint64_t v=0;for(unsigned i=0;i<n;++i)v|=std::uint64_t(bytes[pos++])<<(8*i);return v;};
  Bank candidate{};
  for(auto& w:candidate){auto bits=get(8);std::memcpy(&w.scale,&bits,8);
   if(!std::isfinite(w.scale)||w.scale<=0||w.scale>.001)return false;
   for(auto& c:w.coefficients){const auto u=get(2);const auto v=(u>=32768)?static_cast<int>(u)-65536:static_cast<int>(u);
    if(v==-32768)return false;
    c=static_cast<std::int16_t>(v);}
  }
  if(get(8)!=checksum(bytes,bytes.size()-8))return false;
  std::lock_guard<std::mutex> l(state_->mutex);
  for(std::size_t i=0;i<modules;++i){
   const auto m=static_cast<Module>(i);const auto prior=validate(m,state_->bank[i]),next=validate(m,candidate[i]);
   if(!acceptable(next)||next.max_error>prior.max_error||next.rmse>prior.rmse)return false;
  }
  bool changed=false;for(std::size_t i=0;i<modules;++i)if(candidate[i].coefficients!=state_->bank[i].coefficients||candidate[i].scale!=state_->bank[i].scale)changed=true;
  if(changed){state_->bank=candidate;++state_->revision;}return true;
 }
 // Only these narrowly typed commands are intercepted by the AI runtime;
 // malformed requests cannot fall through to a remote provider.
public:
 static bool is_command(std::string_view p){
  // Reserve the entire namespace even on malformed input. Never send it to a provider.
  const auto first=p.find_first_not_of(" \t\r\n\v\f");
  if(first==std::string_view::npos)return false;
  p.remove_prefix(first);
  constexpr std::string_view tag="/mtb-learning";
  if(p.size()<tag.size())return false;
  for(std::size_t i=0;i<tag.size();++i){
   const char ch=p[i];
   if((ch>='A'&&ch<='Z'?ch+('a'-'A'):ch)!=tag[i])return false;
  }
  return true;
 }
 CommandResult command(const std::string& p){
  if(p=="/mtb-learning"||p=="/mtb-learning status"){
   return {true,"MTB Learning Core: 12 numerical student modules; "+std::to_string(sizeof(Bank))+
     " bytes of resident coefficient storage. Native reference teacher active. Revision "+
     std::to_string(revision())+". Commands: /mtb-learning train; /mtb-learning eval MODULE X Y Z"+weight_status()};
  }
  if(p=="/mtb-learning train"){
   const auto report=retrain(true);
   return {report.installed,std::string(report.installed?"MTB Learning Core: reference fitting and 8,748 held-out checks passed; active models retained unless non-regressing.":"MTB Learning Core: update failed; previous models preserved.")+weight_status()};
  }
  std::istringstream in(p);in.imbue(std::locale::classic());
  std::string prefix,op,name,tail;Input x{};
  if(!(in>>prefix>>op>>name>>x[0]>>x[1]>>x[2])||prefix!="/mtb-learning"||op!="eval"||(in>>tail))
   return {false,"MTB Learning Core: invalid command. Use status, train, or eval MODULE X Y Z."};
  auto it=std::find(names.begin(),names.end(),name);
  if(it==names.end())return {false,"MTB Learning Core: unknown module."};
  const auto m=static_cast<Module>(it-names.begin());
  if(m==Module::ReferenceAnalysis)return {false,"MTB Learning Core: reference analysis requires explicit authorised-reference typed request."};
  const auto answer=query(m,x);
  if(!answer.ok)return {false,"MTB Learning Core: invalid normalized input; each must be finite and in [0,1]."};
  std::ostringstream out;out.imbue(std::locale::classic());out<<std::setprecision(17)
   <<operations[static_cast<std::size_t>(m)]<<": "<<answer.value
   <<(answer.used_student?" (verified compact student)":" (native reference fallback)");
  return {true,out.str()};
 }
};
} // namespace mtb::ai::learning_core
