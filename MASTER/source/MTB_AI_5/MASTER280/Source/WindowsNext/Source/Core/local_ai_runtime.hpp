#pragma once
#include "hm_aml_compat.hpp"
#ifdef MTB_HM_AML_V10_RUNTIME
#include "../../HM_AML_V10/runtime.hpp"
#include "../../HM_AML_V10/own/assistant.hpp"
#endif
#include "mtb_ai_intelligence.hpp"
#include "intelligence/local_learning_context.hpp"
#include "intelligence/reference_excerpt.hpp"
#include "intelligence/mtb_learning_runtime.hpp"
#include "intelligence/mtb_generator_export.hpp"
#include "intelligence/mtb_creative_export.hpp"
#include "intelligence/mtb_prompt_runtime.hpp"
#ifdef _WIN32
#include "npu_detection.hpp"
#endif
#include "sim_make_ai_policy.hpp"
#include "../../../integrations/HybridAI/provider_selector.hpp"
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace mtb::ai {

struct AiTaskRequest {
 std::string prompt;
 std::string domain;
 std::size_t max_context_hits=3;
 bool allow_remote=false;
 bool learn_on_success=false;
 std::string learn_entry_id;
 bool structured_output=false; // Reject structured use of plain-text learning commands.
};

struct AiTaskResponse {
 bool ok=false;
 Provider provider=Provider::None;
 bool used_remote=false;
 bool used_offline_fallback=false;
 // Offline reasoning score. Generated text has no calibrated confidence.
 double confidence=0.0;
 std::string text;
 std::string provenance;
 std::vector<LocalKnowledgeMatch> context_hits;
 std::vector<std::string> warnings;
 std::vector<std::string> action_steps;
 std::vector<std::string> local_evidence_ids;
 bool used_verified_measurement=false;
};

class AiInferenceProvider {
public:
 virtual ~AiInferenceProvider()=default;
 virtual Provider id()const=0;
 virtual bool ready()const=0;
 virtual bool supports_task(const std::string& domain)const=0;
 virtual bool execute(const AiTaskRequest& request,
                      const std::vector<LocalKnowledgeMatch>& local_context,
                      std::string& response_text,
                      std::string& provenance_out)=0;
 virtual bool accepts_local_evidence()const{return false;}
 virtual bool execute_local(const AiTaskRequest& request,
                            const std::vector<LocalKnowledgeMatch>& local_context,
                            const LocalInferenceEvidence&,
                            std::string& response_text,std::string& provenance_out) {
  return execute(request,local_context,response_text,provenance_out);
 }
};

// Local-first MTB AI orchestrator. Combines local hardware/model execution
// (NPU -> GPU -> CPU) with IntelligenceCore (Memory, Reasoning, Retrieval)
// so MTB AI continues reasoning intelligently across all five studios even
// without external AI services.
class LocalAiRuntime {
 std::vector<AiInferenceProvider*> providers_;
 IntelligenceCore intelligence_;
 LocalLearningContext learning_;
 // The banks share their own locks and state with Local AI worker copies.
 // A const preview can be the first operation after Windows startup.
 struct WeightBanks {
  learning_core::Runtime learning;
  generators::Runtime generators;
  creative::Runtime creative;
  bool bind(const std::filesystem::path& root){
   return learning.bind_weights(root)&&generators.bind_weights(root)&&creative.bind_weights(root);
  }
 };
 mutable WeightBanks banks_;
 WeightBanks& active_weights()const {
  if(!bind_weights())throw std::invalid_argument("Invalid local AI weight profile");
  return banks_;
 }
 bool panel_snapshot_=false;
 std::filesystem::path weight_directory()const {
#ifdef MTB_HM_AML_V10_RUNTIME
  // An explicitly empty panel directory is a storage-free session.
  if(panel_snapshot_||!learning_.ai_directory.empty())return learning_.ai_directory;
#endif
  return weights::application_profile();
 }
 ProviderHealthTracker health_{2,30};
 bool offline_first_=true;
 bool online_allowed_=false;
 bool paid_allowed_=false;
 bool external_data_allowed_=false;
 std::uint64_t tick_=0;

 static std::string synthesize_offline_answer(const ReasoningResult& reasoning) {
  if(!reasoning.ok){
   return "Offline local guidance unavailable for prompt: no matching local knowledge entries.";
  }
  return "[Offline MTB AI] "+reasoning.formatted_summary();
 }
 std::vector<Capability> probe_capabilities(const std::string& domain,bool npu_hardware_detected)const {
  std::vector<Capability> caps;
  caps.reserve(providers_.size());
  for(const auto* p:providers_){
   if(!p)continue;
   const bool hardware_ok=(p->id()!=Provider::LocalNpu)||npu_hardware_detected;
   caps.push_back({p->id(),true,p->ready()&&hardware_ok,p->supports_task(domain)});
  }
  return caps;
 }
 AiInferenceProvider* find_provider(Provider id)const {
  for(auto* p:providers_)if(p&&p->id()==id)return p;
  return nullptr;
 }
public:
 // The editor constructs HybridEngine before wWinMain chooses the profile.
 // Bind on first local use, never during global construction or remote work.
 bool bind_weights()const {
  const auto root=weight_directory();
  if(!root.empty()&&!root.is_absolute())return false;
  if(banks_.bind(root))return true;
  // Never retarget a bank shared with a pending worker. Only this snapshot
  // switches to new banks, with no coefficients carried over from the old user.
  WeightBanks fresh;
  if(!fresh.bind(root))return false;
  banks_=std::move(fresh);
  return true;
 }
 void use_panel_learning(const LocalLearningContext& context){
#ifdef MTB_HM_AML_V10_RUNTIME
  if(context.ai_directory.empty()||context.ai_directory!=weight_directory())banks_=WeightBanks{};
#endif
  learning_=context;
  panel_snapshot_=true;
 }
 creative::Runtime& mtb_creative(){return active_weights().creative;}
 const creative::Runtime& mtb_creative()const{return active_weights().creative;}
 generators::Runtime& mtb_generators(){return active_weights().generators;}
 const generators::Runtime& mtb_generators()const{return active_weights().generators;}
 learning_core::Runtime& mtb_learning(){return active_weights().learning;}
 const learning_core::Runtime& mtb_learning()const{return active_weights().learning;}
 LocalLearningContext& learning(){return learning_;}
 const LocalLearningContext& learning()const{return learning_;}
 IntelligenceCore& intelligence(){return intelligence_;}
 const IntelligenceCore& intelligence()const{return intelligence_;}
 LocalKnowledgeBase& knowledge(){return intelligence_.knowledge();}
 const LocalKnowledgeBase& knowledge()const{return intelligence_.knowledge();}
 EpisodicMemoryStore& memory(){return intelligence_.memory();}
 const EpisodicMemoryStore& memory()const{return intelligence_.memory();}
 ProviderHealthTracker& health(){return health_;}
 const ProviderHealthTracker& health()const{return health_;}

 void set_tick(std::uint64_t tick){tick_=tick;}
 std::uint64_t tick()const{return tick_;}

 void configure_policy(bool offline_first,bool online_allowed,bool paid_allowed,bool external_data_allowed) {
  offline_first_=offline_first;
  online_allowed_=online_allowed;
  paid_allowed_=paid_allowed;
  external_data_allowed_=external_data_allowed;
 }
 bool register_provider(AiInferenceProvider* provider) {
  if(!provider||provider->id()==Provider::None)return false;
  for(const auto* existing:providers_)if(existing==provider)return false;
  providers_.push_back(provider);
  return true;
 }
 void unregister_provider(AiInferenceProvider* provider) {
  providers_.erase(std::remove(providers_.begin(),providers_.end(),provider),providers_.end());
 }
 void clear_providers(){providers_.clear();}

 ReasoningResult reason(const ReasoningQuery& query)const {
  return intelligence_.reason(query);
 }
 bool learn(const MemoryEpisode& episode,bool promote_verified_knowledge=true) {
  return intelligence_.learn_from_outcome(episode,promote_verified_knowledge);
 }

 AiTaskResponse execute(const AiTaskRequest& request,bool npu_hardware_detected=true,
                        Provider preferred=Provider::None,StudioDomain default_studio=StudioDomain::Shared) {
  AiTaskResponse response;
  if(request.prompt.empty()||request.prompt.size()>16384)return response;
  // Explicit library lookup stays local even when an LLM is configured.
  if(request.prompt=="/recall"||request.prompt.rfind("/recall ",0)==0){
   if(request.structured_output||request.prompt.size()<=8||!request.max_context_hits)return response;
   const auto query=request.prompt.substr(8);
   const auto evidence=learning_.recall(query,default_studio,request.max_context_hits);
   response.provider=Provider::LocalCpu;
   response.provenance="MTB saved references";
   for(const auto& hit:evidence.references){
    const auto& e=hit.entry;
    if(!response.text.empty())response.text+="\n";
    response.text+=(e.verified&&!e.source.empty()?"[VERIFIED] ":"[UNVERIFIED] ")+e.title+" ("+e.source+")\n";
    response.text+=local_llm_detail::saved_excerpt(e,query);
    response.local_evidence_ids.push_back(e.id);
   }
   response.ok=!response.local_evidence_ids.empty();
   if(!response.ok)response.text="No matching local references in this studio.";
   return response;
  }
  const bool creative_command=creative::Runtime::is_command(request.prompt);
  const bool generator_command=generators::Runtime::is_command(request.prompt);
  const bool learning_command=learning_core::Runtime::is_command(request.prompt);
  const bool prompt_command=prompt::is_command(request.prompt);
  if(creative_command||generator_command||learning_command||prompt_command){
   if(request.structured_output)return response;
   if(!bind_weights()){
    response.text="Local weights are unavailable for this profile. Reopen the local session.";
    response.warnings.push_back(response.text);
    return response;
   }
  }
  if(prompt_command){
   auto reply=prompt::command(banks_.creative,request.prompt,weight_directory());
   response.text=std::move(reply.text);response.ok=reply.ok;response.provider=Provider::LocalCpu;
   response.provenance="MTB original offline categorical prompt planner";
   if(!reply.ok)response.warnings.push_back(response.text);
   return response;
  }
  if(creative_command){
   auto command=creative::user_command(banks_.creative,request.prompt,weight_directory());
#ifdef MTB_GENERATOR_RECALL
   if(command.ok)command.text+=math10::book::export_guidance(request.prompt,weight_directory());
#endif
   response.text=std::move(command.text);response.ok=command.ok;response.provider=Provider::LocalCpu;
   response.provenance="MTB Creative V2 native reference/student";
   if(!command.ok)response.warnings.push_back(response.text);
   return response;
  }
  if(generator_command){
   std::filesystem::path root;
#ifdef MTB_HM_AML_V10_RUNTIME
   root=weight_directory();
#endif
   auto reply=generators::user_command(banks_.generators,request.prompt,root);
#ifdef MTB_GENERATOR_RECALL
   if(reply.ok)reply.text+=math10::book::export_guidance(request.prompt,weight_directory());
#endif
   response.text=std::move(reply.text);
   response.ok=reply.ok;response.provider=Provider::LocalCpu;
   response.provenance="MTB local procedural generators";
   if(!reply.ok)response.warnings.push_back(response.text);
   return response;
  }
  if(learning_command){
   auto command=banks_.learning.command(request.prompt);
   response.text=std::move(command.text);
   response.ok=command.ok;response.provider=Provider::LocalCpu;
   response.provenance="MTB Learning Core native reference/student";
   if(!command.ok)response.warnings.push_back(response.text);
   return response;
  }
#ifdef MTB_HM_AML_V10_RUNTIME
  const bool offline_session=native_session_only||learning_.native_only;
  if(dual::reserved(request.prompt)){
   // No teacher callbacks may run in a native-only session even if a copied context has a handle.
   const auto handle=offline_session?dual::Handle{}:learning_.teachers;
   const auto reply=dual::execute(handle,std::to_string(static_cast<int>(default_studio)),request.prompt);
   response.text=reply.text;
   response.provider=Provider::LocalCpu;
   response.ok=true;
   response.provenance=reply.source;
   return response;
  }
  if(request.prompt.rfind("/math",0)==0){
#ifdef MTB_GENERATOR_RECALL
   if(auto hit=math10::book::query(request.prompt,weight_directory())){
    response.text=*hit;
    response.ok=hit->rfind("Error",0)!=0;
    response.provider=Provider::LocalCpu;
    response.provenance="MTB offline maths recall";
    return response;
   }
#endif
   auto result=math10::command(request.prompt);
   if(!result.empty()){
    response.text=std::move(result);
    response.ok=true;
    response.provider=Provider::LocalCpu;
    response.provenance="MTB HM AML V10 native CPU command";
    return response;
   }
  }
  if(offline_session||own::reserved(request.prompt)){
   auto reply=own::answer(request.prompt,learning_.ai_directory,static_cast<int>(default_studio));
   response.text=std::move(reply.text);
   response.provider=Provider::LocalCpu;
   response.provenance=std::move(reply.source);
   response.ok=!response.text.empty();
   return response;
  }
#endif

  const StudioDomain target_studio=request.domain.empty()?
      default_studio:studio_from_domain_string(request.domain);
  const auto reasoning=intelligence_.reason(
   {request.prompt,target_studio,false,request.max_context_hits,request.max_context_hits?5u:0u});
  const auto& hits=reasoning.retrieved_knowledge;
  response.context_hits=hits;
  response.warnings=reasoning.warnings;
  response.action_steps=reasoning.action_steps;

  const bool remote_permitted=online_allowed_&&paid_allowed_&&external_data_allowed_&&request.allow_remote;
  const Policy policy{remote_permitted,paid_allowed_,external_data_allowed_};
  auto caps=probe_capabilities(request.domain,npu_hardware_detected);

  // Try local providers first (with immediate per-request fallback across NPU -> GPU -> CPU).
  std::optional<LocalInferenceEvidence> evidence;
  std::vector<LocalKnowledgeMatch> local_hits;
  for(int attempt=0;attempt<4;++attempt){
   const Provider local_preferred=(preferred!=Provider::Claude)?preferred:Provider::None;
   const Provider chosen=select_resilient(caps,health_,tick_,Policy{false,false,false},local_preferred);
   if(chosen==Provider::None)break;
   AiInferenceProvider* provider=find_provider(chosen);
   if(!provider)break;
   std::string text,prov;
   const bool accepts_evidence=provider->accepts_local_evidence();
   if(accepts_evidence&&!evidence){
    evidence=learning_.recall(request.prompt,target_studio,request.max_context_hits);
    if(request.max_context_hits)evidence->warnings=reasoning.warnings;
#ifdef MTB_HM_AML_V10_RUNTIME
    if(request.max_context_hits&&learning_.teachers&&chosen==Provider::LocalCpu)
     evidence->paired_note=dual::saved_context(learning_.teachers,std::to_string(static_cast<int>(default_studio)),request.prompt);
#endif
    // Share the caller's reference budget across durable and legacy stores.
    const auto used=evidence->records.size()+evidence->references.size();
    const auto remaining=request.max_context_hits-used;
    local_hits.assign(hits.begin(),hits.begin()+std::min(remaining,hits.size()));
   }
   const bool answered=accepts_evidence?
       provider->execute_local(request,local_hits,*evidence,text,prov):
       provider->execute(request,hits,text,prov);
   if(answered&&!text.empty()){
    if(accepts_evidence){
     for(const auto& ref:evidence->references)response.local_evidence_ids.push_back(ref.entry.id);
     for(const auto& record:evidence->records)response.local_evidence_ids.push_back(record.id);
     response.context_hits=std::move(local_hits);
    }
    health_.record_success(chosen);
    response.ok=true;
    response.provider=chosen;
    response.used_remote=false;
    response.text=std::move(text);
    response.provenance=prov.empty()?"local-provider":std::move(prov);
    for(const auto& h:response.context_hits)intelligence_.knowledge().record_use(h.entry.id);
    if(request.learn_on_success&&!request.learn_entry_id.empty()){
     // A reply is a candidate note. Only explicit outcome reports count as evidence.
     auto& kb=intelligence_.knowledge();
     if(kb.find(request.learn_entry_id)){
      response.warnings.push_back("Skipped saving generated note because the knowledge ID already exists.");
     }else if(!kb.upsert({request.learn_entry_id,request.domain.empty()?"learned":request.domain,
       intelligence_detail::utf8_prefix(request.prompt,128),response.text,{"learned","local"},response.provenance,false,1})){
      response.warnings.push_back("Could not save generated note to local knowledge.");
     }
    }
    return response;
   }
   health_.record_failure(chosen,tick_);
   for(auto& c:caps)if(c.provider==chosen)c.ready=false;
   if(chosen==preferred)preferred=Provider::None;
  }

  // Only attempt remote provider if explicitly allowed by both project policy and request.
  if(remote_permitted&&!health_.in_cooldown(Provider::Claude,tick_)){
   for(const auto& c:caps){
    if(c.provider==Provider::Claude&&provider_allowed(c,policy)){
     AiInferenceProvider* remote=find_provider(Provider::Claude);
     if(remote){
      std::string text,prov;
      if(remote->execute(request,hits,text,prov)&&!text.empty()){
       health_.record_success(Provider::Claude);
       response.ok=true;
       response.provider=Provider::Claude;
       response.used_remote=true;
       response.text=std::move(text);
       response.provenance=prov.empty()?"remote-claude":std::move(prov);
       return response;
      }
      health_.record_failure(Provider::Claude,tick_);
     }
     break;
    }
   }
  }

  // Deterministic offline reasoning fallback across all five studios.
  if(reasoning.ok){
   response.ok=true;
   response.provider=Provider::None;
   response.used_remote=false;
   response.used_offline_fallback=true;
   response.confidence=reasoning.confidence;
   response.text=synthesize_offline_answer(reasoning);
   const auto selected=std::find_if(hits.begin(),hits.end(),[&](const auto& hit){
    return hit.entry.id==reasoning.primary_entry_id;
   });
   response.provenance=selected==hits.end()?"episodic-memory":selected->entry.provenance;
   for(const auto& h:hits)intelligence_.knowledge().record_use(h.entry.id);
  }
  return response;
 }
};

} // namespace mtb::ai
