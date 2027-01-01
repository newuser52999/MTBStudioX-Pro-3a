// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#pragma once
#ifdef MTB_GENERATOR_RECALL
#include "../../../HM_AML_V10/book/generator.hpp"
#endif
#include "mtb_prompt_weights.hpp"
#include "mtb_creative_runtime.hpp"
#include <charconv>
#include <algorithm>
#include <type_traits>
#include <sstream>
#include <locale>
#include <string>
#include <string_view>
#include <variant>

namespace mtb::ai::prompt {
inline constexpr std::array<std::string_view,domains> domain_names{"image","video","stage","audio","mesh","character","movie","music-plan"};
inline constexpr std::array<std::string_view,themes> theme_names{"natural","industrial","fantasy","futuristic"};
inline constexpr std::array<std::string_view,4> detail_names{"minimal","balanced","rich","intricate"};
inline constexpr std::array<std::string_view,4> scale_names{"compact","medium","large","expanded"};
inline constexpr std::string_view families[domains][4]={
 {"stone","brushed metal","wood","fabric"},
 {"quiet orbit","slow reveal","sweeping orbit","dynamic orbit"},
 {"gentle exploration","obstacle emphasis","complex route","challenging route"},
 {"metal impact","mechanical rumble","wind gust","air sweep"},
 {"rounded block","rock","lathe","high-detail lathe"},
 {"field researcher","mechanic","wayfinder","pilot"},
 {"discovery","repair mission","journey","rescue"},
 {"ambient soundscape","rhythmic instrumental brief","orchestral mood brief","electronic texture brief"}
};
struct Plan{bool ok=false;Domain domain=Domain::Image;Theme theme=Theme::Natural;std::uint64_t seed=0;unsigned family=0,detail=0,scale=0;};
inline bool valid(const Plan& p){return p.ok&&valid(p.domain,p.theme)&&p.family<4&&p.detail<4&&p.scale<4;}
inline Plan make_plan(Domain d,Theme t,std::uint64_t seed){
 if(!valid(d,t))return {};
 auto state=seed^(std::uint64_t(static_cast<unsigned>(d))<<32)^(std::uint64_t(static_cast<unsigned>(t))<<40);
 // Three independent weighted grammar choices conditioned on domain and theme.
 Plan p{true,d,t,seed};
 p.family=sample(prompt_weights[row_index(d,t,0)],state);
 p.detail=sample(prompt_weights[row_index(d,t,1)],state);
 p.scale=sample(prompt_weights[row_index(d,t,2)],state);
 return p;
}
inline std::string describe(const Plan& p){
 if(!valid(p))return {};
 std::ostringstream o;o.imbue(std::locale::classic());
 o<<"MTB prompt plan: "<<domain_names[static_cast<unsigned>(p.domain)]<<" / "<<theme_names[static_cast<unsigned>(p.theme)]
  <<" / "<<families[static_cast<unsigned>(p.domain)][p.family]<<"; "<<detail_names[p.detail]<<" detail; "<<scale_names[p.scale]<<" scale; seed "<<p.seed<<".";
 if(p.domain==Domain::Character)o<<" Original character design brief: establish silhouette, clothing layers, functional accessories and a distinct goal. No character mesh generated.";
 if(p.domain==Domain::Movie)o<<" Original story outline: establish the setting, introduce a complication, resolve with a visual payoff. No full movie generated.";
 if(p.domain==Domain::MusicPlan)o<<" Original text-only mood and instrumentation brief; no melody, score or audio generated.";
 if(static_cast<unsigned>(p.domain)<=static_cast<unsigned>(Domain::Mesh))o<<" Supports a bounded local Creative V2 preview.";
 return o.str();
}
using Preview=std::variant<std::monostate,creative::Material,creative::Cinematic,creative::Stage,creative::Sound,creative::Mesh>;
inline bool preview_ok(const Preview& p){return std::visit([](const auto& x){using T=std::decay_t<decltype(x)>;if constexpr(std::is_same_v<T,std::monostate>)return false;else return x.ok;},p);}
inline Preview preview(const creative::Runtime& r,const Plan& p){
 if(!valid(p))return {};
 constexpr auto S=creative::Mode::VerifiedStudent;
 const double style=.18+.20*p.detail, amount=.2+.22*p.family;
 switch(p.domain){
 case Domain::Image:return r.material_preview(static_cast<creative::MaterialKind>(p.family),32+16*p.scale,32+16*p.scale,style,p.seed,S);
 case Domain::Video:return r.cinematic_preview(32+16*p.scale,24+12*p.scale,4+2*p.scale,24,style,amount,S);
 case Domain::Stage:return r.stage_preview(40+8*p.scale,40+8*p.scale,.15+.09*p.detail+.16*p.family,p.seed,S);
 case Domain::Audio:{
  constexpr creative::SoundKind kinds[]{creative::SoundKind::MetalHit,creative::SoundKind::MechanicalRumble,creative::SoundKind::WindGust,creative::SoundKind::AirSweep};
  return r.sound_preview(kinds[p.family],16000,.2+.15*p.scale,style,.5,.3,.15,p.seed,S);
 }
 case Domain::Mesh:{
  constexpr creative::ShapeKind kinds[]{creative::ShapeKind::RoundedBlock,creative::ShapeKind::Rock,creative::ShapeKind::Lathe,creative::ShapeKind::Lathe};
  return r.mesh_preview(kinds[p.family],24+8*p.scale,32+8*p.scale,style,p.seed,S);
 }
 default:return {};
 }
}
struct Command{bool ok=false;std::string text;};
inline bool is_command(std::string_view p){
 auto i=p.find_first_not_of(" \t\r\n\v\f");if(i==std::string_view::npos)return false;p.remove_prefix(i);
 constexpr std::string_view tag="/mtb-prompt";
 if(p.size()<tag.size())return false;
 for(std::size_t j=0;j<tag.size();++j){char ch=p[j];if((ch>='A'&&ch<='Z'?ch+('a'-'A'):ch)!=tag[j])return false;}
 return true;
}
inline Command command(const creative::Runtime& runtime,const std::string& input, [[maybe_unused]] const std::filesystem::path& root={}){
 constexpr auto usage="Use /mtb-prompt status, /mtb-prompt verify, or /mtb-prompt plan|preview DOMAIN THEME SEED. Domains: image video stage audio mesh character movie music-plan. Themes: natural industrial fantasy futuristic.";
 if(input.size()>256)return {false,usage};
 if(input=="/mtb-prompt"||input=="/mtb-prompt status")return {true,"MTB Prompt: 384-byte locally trained conditional categorical bank; 8 domains, 4 themes; weighted original plans. No web access. "+std::string(usage)};
 if(input=="/mtb-prompt verify"){
  const auto v=verify(prompt_weights);
  return {v.accepted,"MTB Prompt: "+std::to_string(v.samples)+" independent synthetic held-out labels; "+std::to_string(v.passed_rows)+"/"+std::to_string(rows)+" distributions passed."};
 }
 std::istringstream in(input);in.imbue(std::locale::classic());std::string tag,action,domain,theme,seed,extra;
 if(!(in>>tag>>action>>domain>>theme>>seed)||(in>>extra)||tag!="/mtb-prompt"||(action!="plan"&&action!="preview"))return {false,usage};
 auto di=std::find(domain_names.begin(),domain_names.end(),domain);
 auto ti=std::find(theme_names.begin(),theme_names.end(),theme);
 std::uint64_t n=0;const auto parse=std::from_chars(seed.data(),seed.data()+seed.size(),n);
 if(di==domain_names.end()||ti==theme_names.end()||parse.ec!=std::errc{}||parse.ptr!=seed.data()+seed.size())return {false,usage};
 const auto p=make_plan(static_cast<Domain>(di-domain_names.begin()),static_cast<Theme>(ti-theme_names.begin()),n);
 auto summary=describe(p);
#ifdef MTB_GENERATOR_RECALL
 if(p.ok)summary+=math10::book::guidance(static_cast<unsigned>(p.domain),root);
#endif
 if(action=="plan")return {p.ok,summary};
 if(static_cast<unsigned>(p.domain)>static_cast<unsigned>(Domain::Mesh))return {false,summary+" This domain is planning only."};
 auto media=preview(runtime,p);
 return {preview_ok(media),summary+(preview_ok(media)?" Verified local in-memory preview produced; generator weights unchanged.":" Preview failed.")};
}
} // namespace mtb::ai::prompt
