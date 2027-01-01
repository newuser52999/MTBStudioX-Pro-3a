// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Bounded original text recipes; no foundation model, external provider or downloaded weights.
#pragma once
#include "../mtb_shared_pool.hpp"
#include "mtb_creative_assets.hpp"
#include "mtb_prompt_v1_weights.hpp"
#include <memory>
#include <string_view>
#include <variant>

namespace mtb::ai::creative::prompt_v1 {
enum class Family : std::uint8_t {Text3D,Stage,Asset,Video,Movie,Music};
inline constexpr std::array<std::string_view,6> family_names{"text3d","stage","asset","video","movie","music"};
inline constexpr std::size_t payload_bytes=sizeof(scales)+sizeof(coefficients);
static_assert(payload_bytes==8784,"six-family learned payload");
static_assert(coefficients[0].size()==120,"degree-seven Chebyshev basis prefix");
inline bool valid_family(Family f){return static_cast<unsigned>(f)<family_names.size();}
inline bool family_from(std::string_view t,Family& f){
 for(unsigned i=0;i<family_names.size();++i){
  if(t==family_names[i]){f=static_cast<Family>(i);return true;}
 }
 return false;
}
inline Input reference(Family f,const Input& x){
 const double a=x[0],b=x[1],c=x[2],s=std::sin(pi*a),t=std::sin(pi*b),u=std::sin(pi*c);
 switch(f){
 case Family::Text3D:return {.12+.62*b+.15*a*c+.06*s*b,.15+.75*a+.06*c,.12+.68*a+.13*c+.04*b*(1-a)};
 case Family::Stage:return {.06+.57*c+.18*b+.11*a*c+.04*t*(1-a),.08+.74*a+.10*c,.16+.62*a+.16*b};
 case Family::Asset:return {.11+.57*b+.22*a*c+.06*u*(1-b),.12+.48*b+.32*a+.04*u,.09+.78*a+.09*c};
 case Family::Video:return {.10+.72*b+.12*a*c,.06+.78*c+.10*a*b+.04*u*a,.13+.65*a+.16*c};
 case Family::Movie:return {.12+.58*b+.18*c+.07*s*b,.08+.67*c+.15*a*b,.12+.52*a+.30*c};
 case Family::Music:return {.05+.75*c+.14*b+.04*s,.04+.62*a+.24*c+.07*t*(1-a),.10+.65*b+.18*a*(1-c)};
 }
 return {};
}
struct Controls {bool ok=false;Input values{};Evidence evidence;};
inline Controls evaluate(Family f,const Input& x,Mode mode,const decltype(scales)& ws=scales,const decltype(coefficients)& wq=coefficients){
 if(!valid_family(f)||!generators::valid_mode(mode)||!std::all_of(x.begin(),x.end(),valid))return {};
 Controls out;out.values=reference(f,x);
 if(mode==Mode::VerifiedStudent){
  // Reuse the Creative V2 basis, prefix of total degree <=7. No second inference runtime.
  const auto candidates=dispatch::rows<3>(basis(x),ws,wq,3*static_cast<unsigned>(f));
  for(unsigned k=0;k<3;++k){
   const double z=candidates[k];
   const double e=std::abs(z-out.values[k]);
   if(valid(z)&&e<=.001){const auto target=out.values[k];out.values[k]=reconcile_control(z,target,true);++out.evidence.student_samples;out.evidence.max_accepted_error=(std::max)(out.evidence.max_accepted_error,control_error(out.values[k],target));}
   else ++out.evidence.native_samples;
  }
 }else out.evidence.native_samples=3;
 out.ok=std::all_of(out.values.begin(),out.values.end(),valid);return out;
}
struct Recipe{
 bool ok=false;Family family=Family::Text3D;Input input{};Controls control;
 ShapeKind shape=ShapeKind::RoundedBlock;MaterialKind material=MaterialKind::Stone;bool minor=false;
};
inline bool whitespace(char ch){return ch==' '||ch=='\t'||ch=='\r'||ch=='\n';}
inline Recipe recipe(Family family,std::string_view text,Mode mode,const decltype(scales)& ws=scales,const decltype(coefficients)& wq=coefficients){
 if(!valid_family(family)||text.empty()||text.size()>160||!generators::valid_mode(mode))return {};
 Recipe r;r.family=family;unsigned flags=0,tokens=0;
 const auto put=[&](unsigned axis,double value){const unsigned flag=1u<<axis;if(flags&flag)return false;flags|=flag;r.input[axis]=value;return true;};
 while(!text.empty()){
  while(!text.empty()&&whitespace(text.front()))text.remove_prefix(1);
  if(text.empty())break;
  std::size_t n=0;while(n<text.size()&&!whitespace(text[n]))++n;
  if(n>20||++tokens>8)return {};
  auto token=text.substr(0,n);text.remove_prefix(n);
  // Closed vocabulary: no remote requests or silent approximation of arbitrary text.
  if(token=="low"||token=="medium"||token=="high"){if(!put(0,token=="low"?.15:token=="medium"?.5:.85))return {};}
  else if(token=="soft"||token=="neutral"||token=="dramatic"){if(!put(1,token=="soft"?.15:token=="neutral"?.5:.85))return {};}
  else if(token=="calm"||token=="steady"||token=="energetic"){if(!put(2,token=="calm"?.15:token=="steady"?.5:.85))return {};}
  else if((family==Family::Text3D||family==Family::Asset)&&(token=="block"||token=="rock"||token=="lathe")){
   if(flags&8)return {};
   flags|=8;r.shape=token=="block"?ShapeKind::RoundedBlock:token=="rock"?ShapeKind::Rock:ShapeKind::Lathe;
  }else if(family==Family::Asset&&(token=="stone"||token=="metal"||token=="wood"||token=="fabric")){
   if(flags&16)return {};
   flags|=16;r.material=token=="stone"?MaterialKind::Stone:token=="metal"?MaterialKind::BrushedMetal:token=="wood"?MaterialKind::Wood:MaterialKind::Fabric;
  }else if(family==Family::Music&&(token=="major"||token=="minor")){
   if(flags&32)return {};
   flags|=32;r.minor=token=="minor";
  }else if((family==Family::Stage&&token=="rooms")||(family==Family::Video&&token=="loop")||
           (family==Family::Movie&&token=="sequence")||(family==Family::Music&&token=="instrumental")){
   if(flags&64)return {};
   flags|=64;
  }else return {};
 }
 if((flags&7)!=7||((family==Family::Text3D||family==Family::Asset)&&!(flags&8))||(family==Family::Asset&&!(flags&16)))return {};
 r.control=evaluate(family,r.input,mode,ws,wq);r.ok=r.control.ok;return r;
}
inline unsigned bin(double x,unsigned n){return static_cast<unsigned>(std::lround(std::clamp(x,0.,1.)*n));}
inline unsigned rings_for(double x){return 24+4*bin(x,12);}
inline unsigned segments_for(double x){return 32+4*bin(x,16);}
inline unsigned video_width(double x){return 48+16*bin(x,5);}
struct AssetPreview {Mesh geometry;Material material;};
struct Shot {std::size_t index=0,first_frame=0,frames=0;double style=0,orbit=0;};

class MoviePlan {
 std::shared_ptr<const Bank> bank_;mtb::memory::CreativeBuffer<Shot> shots_;unsigned w_=0,h_=0,fps_=0;double base_style_=0;Mode mode_=Mode::Native;
public:
 static MoviePlan build(const Bank& bank,const Recipe& r,Mode mode){
  MoviePlan out;
  if(!r.ok||r.family!=Family::Movie||!r.control.ok||
     !std::all_of(r.input.begin(),r.input.end(),valid)||!std::all_of(r.control.values.begin(),r.control.values.end(),valid)||
     !generators::valid_mode(mode))return out;
  const auto& c=r.control.values;out.w_=video_width(r.input[0]);out.h_=3*out.w_/4;out.fps_=24;out.mode_=mode;out.base_style_=c[0];
  // Same scene IDs/geometry; shot-level lighting and motion variation, intentionally cut at boundaries.
  const unsigned count=3+bin(c[2],3);const unsigned frames=14+2*bin(c[2],9);
  std::size_t first=0;
  for(unsigned i=0;i<count;++i){
   const double x=(first+.5*(frames-1))/(count*frames-1.);
   out.shots_.push_back({i,first,frames,movie_style(c[0],x),
       c[1]});first+=frames;
  }
  // Keep one immutable accepted-bank snapshot for consistent lazy rendering across retraining.
  out.bank_=mtb::memory::creative_model<Bank>(bank);return out;
 }
 bool ok()const{return bool(bank_)&&!shots_.empty();}
 unsigned width()const{return w_;}unsigned height()const{return h_;}unsigned fps()const{return fps_;}
 const mtb::memory::CreativeBuffer<Shot>& shots()const{return shots_;}
 std::size_t frame_count()const{return shots_.empty()?0:shots_.back().first_frame+shots_.back().frames;}
 Cinematic render(std::size_t i)const try {
  if(!ok()||i>=shots_.size())return {};
  const auto& s=shots_[i];
  return cinematic_quality(*bank_,w_,h_,s.frames,fps_,base_style_,s.orbit,mode_,true,true,s.first_frame,frame_count(),true,true);
 }catch(const std::bad_alloc&){return {};}
 template<class Sink> bool stream(Sink&& sink)const{
  if(!ok())return false;
  for(std::size_t i=0;i<shots_.size();++i){
   auto clip=render(i);if(!clip.ok||!sink(shots_[i],clip))return false; // one clip at a time
  }
  return true;
 }
};

struct Note {unsigned tick=0,ticks=0,midi=0;};
using Voicing=std::array<int,3>;
struct MusicPreview {Sound sound;unsigned bpm=0,bars=0;mtb::memory::CreativeBuffer<Note> notes;std::array<Voicing,4> chords{};double voice_cost=0,greedy_cost=0;};
inline double voice_distance(const Voicing& a,const Voicing& b){double v=0;for(unsigned i=0;i<3;++i){const auto d=a[i]-b[i];v+=d*d;}return v;}
struct VoicingPlan{std::array<Voicing,4> chords{};double cost=0,greedy=0;};
inline VoicingPlan voice_plan(const std::array<Voicing,4>& originals){
 // Global sequence optimization on the finite original voicing graph.
 // No learned music or pre-existing score.
 std::array<mtb::memory::CreativeBuffer<Voicing>,4> candidates;candidates[0].push_back(originals[0]);
 for(unsigned bar=1;bar<4;++bar){const auto raw=originals[bar];
  for(int a=-1;a<=1;++a)for(int b=-1;b<=1;++b)for(int c=-1;c<=1;++c){
   Voicing v{raw[0]+12*a,raw[1]+12*b,raw[2]+12*c};std::sort(v.begin(),v.end());
   if(v[0]>=36&&v[2]<=84&&v[0]!=v[1]&&v[1]!=v[2])candidates[bar].push_back(v);
  }
  auto& v=candidates[bar];std::sort(v.begin(),v.end());v.erase(std::unique(v.begin(),v.end()),v.end());
  if(v.empty())v.push_back(raw);
 }
 std::array<mtb::memory::CreativeBuffer<double>,4> dp;std::array<mtb::memory::CreativeBuffer<unsigned>,4> parent;
 dp[0]={0};Voicing previous=originals[0];VoicingPlan out;
 for(unsigned i=1;i<4;++i){double greedy=1e100;Voicing greedy_v{};
  dp[i].assign(candidates[i].size(),1e100);parent[i].resize(candidates[i].size());
  for(unsigned j=0;j<candidates[i].size();++j){const auto& v=candidates[i][j];const auto d=voice_distance(previous,v);
   if(d<greedy){greedy=d;greedy_v=v;}
   for(unsigned k=0;k<candidates[i-1].size();++k){const auto cost=dp[i-1][k]+voice_distance(candidates[i-1][k],v);
    if(cost<dp[i][j]){dp[i][j]=cost;parent[i][j]=k;}}
  }out.greedy+=greedy;previous=greedy_v;
 }
 unsigned best=static_cast<unsigned>(std::min_element(dp[3].begin(),dp[3].end())-dp[3].begin());out.cost=dp[3][best];
 for(unsigned bar=3;bar>0;--bar){out.chords[bar]=candidates[bar][best];best=parent[bar][best];}out.chords[0]=originals[0];return out;
}

inline double frequency(unsigned midi){return 440*std::exp2((int(midi)-69)/12.);}
inline double fade(double t,double duration){
 const double window=(std::min)(.035,duration*.2);
 if(window<=0||t<0||t>=duration)return 0;
 if(t>=window&&duration-t>=window)return 1.;
 const double a=std::clamp(t/window,0.,1.),b=std::clamp((duration-t)/window,0.,1.);
 return smooth(a)*smooth(b); // C2 joins at note boundaries
}
// Continuous phase, complementary raised-cosine crossfade between original
// generated chords. Shared pitches do not restart or receive an amplitude bump.
inline double pad_sample(const std::array<std::array<double,3>,4>& chords,double t,double bar_seconds){
 if(!std::isfinite(t)||!(bar_seconds>0)||t<0||t>=4*bar_seconds)return 0.;
 const auto bar=(std::min)(3u,static_cast<unsigned>(t/bar_seconds));
 const double bt=t-bar*bar_seconds,transition=(std::min)(.12,bar_seconds*.125);
 const auto value=[&](unsigned b){double v=0;for(const auto hz:chords[b])v+=std::sin(2*pi*hz*t);return v/3;};
 double pad=value(bar);
 if(bar>0&&bt<transition){const double blend=.5-.5*std::cos(pi*bt/transition);pad=mix(value(bar-1),pad,blend);}
 return .12*fade(t,4*bar_seconds)*pad;
}
// Small original stereo room preview: two bounded feed-forward reflections.
// No recursive feedback, no extra track, no persistent state, no score samples.
struct EarlyReflection {
 double prev_l=0,prev_r=0,older_l=0,older_r=0;
 std::array<double,1920> left{},right{};std::size_t index=0;
 std::array<double,2> process(double l,double r,double wet){
  const auto at=[&](unsigned d){return (index+left.size()-d)%left.size();};
  const double a=right[at(701)],b=left[at(887)],c=left[at(1319)],d=right[at(1499)];
  // Binomial low-pass on reflected paths only, unity DC gain.
  left[index]=.25*(l+2*prev_l+older_l);right[index]=.25*(r+2*prev_r+older_r);
  older_l=prev_l;older_r=prev_r;prev_l=l;prev_r=r;
  index=(index+1)%left.size();
  wet=std::clamp(wet,0.,.26);
  return {(1-wet)*l+wet*(.65*a+.35*c),(1-wet)*r+wet*(.65*b+.35*d)};
 }
};
// Cache per-note invariants and reuse a single exponential per sample.
struct HarmonicPlan{
 double hz=0,duration=0,norm=1;unsigned count=0;
 std::array<double,6> amp{};
 static HarmonicPlan make(double hz,double duration,double brightness,unsigned rate){
  HarmonicPlan p;if(!(hz>0)||!(duration>0)||!std::isfinite(hz+duration+brightness))return p;
  p.hz=hz;p.duration=duration;double a=1;const double step=std::clamp(brightness,0.,.45);
  for(unsigned h=1;h<=6&&h*hz<.45*rate;++h){p.amp[p.count++]=a;a*=step;}
  p.norm=(std::max)(1.,h30::sum(p.amp.data(),p.count));return p;
 }
 double sample(double t)const{
  if(!count||t<0||t>=duration||!std::isfinite(t))return 0;
  const double phase=2*pi*hz*t,decay=std::exp(-.7*t/duration);
  double v=0,power=1;
  for(unsigned j=0;j<count;++j){v+=amp[j]*power*std::sin((j+1)*phase);power*=decay;}
  return v/norm;
 }
};
inline double harmonic_tone(double hz,double t,double duration,double brightness,unsigned rate){
 return HarmonicPlan::make(hz,duration,brightness,rate).sample(t);
}
inline double original_pulse(double t,bool accent){
 const double duration=accent?.18:.09;if(!std::isfinite(t)||t<0||t>=duration)return 0;
 const double amp=fade(t,duration)*std::exp(-t*(accent?14.:32.));
 if(!accent)return amp*(.65*std::sin(2*pi*620*t)+.35*std::sin(2*pi*997*t));
 const double phase=2*pi*(45*t+(48./35.)*(-std::expm1(-35*t)));
 return amp*(.7*std::sin(phase)+.3*std::sin(2*phase));
}
inline MusicPreview music(const Recipe& r,std::uint64_t seed){
 MusicPreview out;
 if(!r.ok||r.family!=Family::Music||!r.control.ok||!std::all_of(r.control.values.begin(),r.control.values.end(),valid))return out;
 const auto c=r.control.values;out.bpm=72+bin(c[0],80);out.bars=4;
 constexpr unsigned rate=24000,ticks=32; // 4 bars, 8 eighth-note ticks per bar
 const double tick_seconds=30./out.bpm;
 const std::array<unsigned,7> scale=r.minor?std::array<unsigned,7>{0,2,3,5,7,8,10}:std::array<unsigned,7>{0,2,4,5,7,9,11};
 const unsigned root=48+static_cast<unsigned>(step(seed)%12);
 const auto pitch=[&](unsigned degree){return root+12*(degree/7)+scale[degree%7];};
 unsigned degree=5+static_cast<unsigned>(step(seed)%5);
 // New seed-specific original note sequence; no songs, source recordings or external score.
 for(unsigned tick=0;tick<ticks;){
  const unsigned length=(random01(seed)<c[1]||tick+1>=ticks||tick%8==7)?1:2;
  const int shift=int(step(seed)%5)-2;degree=static_cast<unsigned>(std::clamp(int(degree)+shift,4,16));
  out.notes.push_back({tick,length,pitch(degree)});tick+=length;
 }
 std::array<Voicing,4> raw{};
 for(unsigned bar=0;bar<4;++bar){const unsigned d=static_cast<unsigned>(step(seed)%7);raw[bar]={int(pitch(d)),int(pitch(d+2)),int(pitch(d+4))};}
 const auto plan=voice_plan(raw);out.chords=plan.chords;out.voice_cost=plan.cost;out.greedy_cost=plan.greedy;
 std::array<std::array<double,3>,4> chords{};
 for(unsigned bar=0;bar<4;++bar)for(unsigned j=0;j<3;++j)chords[bar][j]=frequency(static_cast<unsigned>(out.chords[bar][j]));
 // Second dynamic program chooses an original scale-note contour through the
 // generated rhythm. Penalize large leaps, off-chord strong beats and large
 // deviation from the original seed-conditioned target contour.
 constexpr unsigned states=13;mtb::memory::CreativeBuffer<std::array<double,states>> dp(out.notes.size());
 mtb::memory::CreativeBuffer<std::array<unsigned,states>> back(out.notes.size());
 for(unsigned i=0;i<out.notes.size();++i){const auto& n=out.notes[i];const auto& chord=out.chords[n.tick/8];
  for(unsigned j=0;j<states;++j){const auto m=pitch(j+4);const int error=int(m)-int(n.midi);
   bool chordtone=false;for(auto v:chord)chordtone|=(v%12==int(m%12));
   const double emit=.11*error*error+(!chordtone&&(n.tick%4==0||i+1==out.notes.size())?5.5:0);
   if(i==0){dp[i][j]=emit;continue;}
   dp[i][j]=1e100;for(unsigned k=0;k<states;++k){const int leap=std::abs(int(m)-int(pitch(k+4)));
    const double cost=dp[i-1][k]+emit+.09*leap*leap+(leap>7?4.:0.)+(leap==0?.25:0.);
    if(cost<dp[i][j]){dp[i][j]=cost;back[i][j]=k;}
   }
  }
 }
 unsigned best=static_cast<unsigned>(std::min_element(dp.back().begin(),dp.back().end())-dp.back().begin());
 for(std::size_t i=out.notes.size();i>0;--i){out.notes[i-1].midi=pitch(best+4);if(i>1)best=back[i-1][best];}
 const auto samples=static_cast<std::size_t>(std::ceil(ticks*tick_seconds*rate));
 if(samples>generators::output_budget/(2*sizeof(std::int16_t)))return {};
 auto& sound=out.sound;sound.rate=rate;sound.stereo_pcm.resize(samples*2);sound.evidence=r.control.evidence;
 mtb::memory::CreativeBuffer<HarmonicPlan> lead_plans;lead_plans.reserve(out.notes.size());
 mtb::memory::CreativeBuffer<std::array<double,2>> pans;pans.reserve(out.notes.size());
 const double brightness=.08+.28*c[2];
 for(unsigned j=0;j<out.notes.size();++j){const auto& n=out.notes[j];
  lead_plans.push_back(HarmonicPlan::make(frequency(n.midi),n.ticks*tick_seconds,brightness,rate));
  const double pan=.5+.20*std::sin(2*pi*j/11.);pans.push_back({std::sqrt(1-pan),std::sqrt(pan)});
 }
 std::array<HarmonicPlan,4> bass_plans{};
 for(unsigned j=0;j<4;++j)bass_plans[j]=HarmonicPlan::make(frequency(unsigned(raw[j][0]-12)),4*tick_seconds,.12,rate);
 unsigned note_index=0;EarlyReflection room;SubsonicFilter cleanL(rate),cleanR(rate);
 mtb::memory::CreativeBuffer<V3> block;
 if(proc::backend.load())try{block.resize((std::min)(samples,std::size_t(65536)));}catch(const std::bad_alloc&){}
 proc::Buffer processed;
 for(std::size_t i=0;i<samples;++i){
  const double t=double(i)/rate;
  while(note_index+1<out.notes.size()&&t>=(out.notes[note_index].tick+out.notes[note_index].ticks)*tick_seconds)++note_index;
  const auto& n=out.notes[note_index];const double local=t-n.tick*tick_seconds;
  const double env=fade(local,n.ticks*tick_seconds);
  const double lead=.36*env*lead_plans[note_index].sample(local);
  const double pad=pad_sample(chords,t,8*tick_seconds);
  const auto bar=(std::min)(3u,unsigned(t/(8*tick_seconds)));const double beat=std::fmod(t,4*tick_seconds);
  const double bass=.11*fade(beat,4*tick_seconds)*bass_plans[bar].sample(beat);
  const double pulse_time=std::fmod(t,2*tick_seconds);const bool accent=unsigned(t/(2*tick_seconds))%2==0;
  const double pulse=(.055+.035*c[2])*original_pulse(pulse_time,accent);
  const auto pan=pans[note_index];
  const auto q=[](double x){return static_cast<std::int16_t>(std::lround(32767*std::clamp(x,-1.,1.)));};
  auto stereo=room.process(lead*pan[0]+(pad+bass+pulse)*.7071067811865476,lead*pan[1]+(pad+bass+pulse)*.7071067811865476,.08+.14*c[1]);
  stereo[0]=cleanL.process(stereo[0]);stereo[1]=cleanR.process(stereo[1]);
  const auto end=fade(t,ticks*tick_seconds);
  if(block.empty()){
   sound.stereo_pcm[2*i]=q(stereo[0]*end);sound.stereo_pcm[2*i+1]=q(stereo[1]*end);
   continue;
  }
  auto count=i%block.size()+1;
  block[count-1]={stereo[0],stereo[1],end};
  if(count==block.size()||i+1==samples){
   bool gpu=proc::run(processed,StereoPCM,count,[&](std::size_t k,double* z){
    std::copy_n(block[k].begin(),3,z);
   });
   for(std::size_t k=0;k<count;++k)for(unsigned ch=0;ch<2;++ch)
    sound.stereo_pcm[2*(i+1-count+k)+ch]=gpu?std::int16_t(processed[k*3+ch]):q(block[k][ch]*block[k][2]);
  }
 }
 // Endpoint silence protects preview concatenation from clicks.
 sound.stereo_pcm[0]=sound.stereo_pcm[1]=sound.stereo_pcm[2*samples-2]=sound.stereo_pcm[2*samples-1]=0;
 sound.ok=true;return out;
}
using Product=std::variant<std::monostate,Mesh,Stage,AssetPreview,Cinematic,MoviePlan,MusicPreview>;
struct Result {bool ok=false;Recipe plan;Product product;};
// Shared by the legacy prompt path and the asset mode selector.
inline Result generate_asset(const Bank& bank,const Recipe& r,std::uint64_t seed,Mode mode,Mesh* supplied=nullptr){
 Result out;
 if(!r.ok||r.family!=Family::Asset||!r.control.ok||!generators::valid_mode(mode))return out;
 const auto& c=r.control.values;
 if(!std::all_of(c.begin(),c.end(),valid))return out;
 out.plan=r;
 AssetPreview z;
 z.geometry=supplied?std::move(*supplied):mesh(bank,r.shape,rings_for(c[2]),segments_for(c[2]),c[0],seed,mode,true);
 const auto size=32+16*bin(c[2],7);
 z.material=material(bank,r.material,size,size,c[1],seed,mode,true);
 out.ok=z.geometry.ok&&z.material.ok;
 if(out.ok)out.product=std::move(z);
 return out;
}
inline Result generate(const Bank& bank,Family f,std::string_view text,std::uint64_t seed,Mode mode,const decltype(scales)& ws=scales,const decltype(coefficients)& wq=coefficients){
 Result out;out.plan=recipe(f,text,mode,ws,wq);if(!out.plan.ok)return out;
 const auto& r=out.plan;const auto& c=r.control.values;
 switch(f){
 case Family::Text3D:{auto z=mesh(bank,r.shape,rings_for(c[1]),segments_for(c[2]),c[0],seed,mode,true);out.ok=z.ok;if(out.ok)out.product=std::move(z);break;}
 case Family::Stage:{auto z=stage(bank,32+8*bin(c[1],8),32+8*bin(c[2],8),c[0],seed,mode,true);out.ok=z.ok;if(out.ok)out.product=std::move(z);break;}
 case Family::Asset:return generate_asset(bank,r,seed,mode);
 case Family::Video:{const auto w=video_width(r.input[0]);auto z=cinematic_quality(bank,w,3*w/4,12+2*bin(c[2],12),24,c[0],c[1],mode,true,false,0,0,true);out.ok=z.ok;if(out.ok)out.product=std::move(z);break;}
 case Family::Movie:{auto z=MoviePlan::build(bank,r,mode);out.ok=z.ok();if(out.ok)out.product=std::move(z);break;}
 case Family::Music:{auto z=music(r,seed);out.ok=z.sound.ok;if(out.ok)out.product=std::move(z);break;}
 }
 return out;
}
} // namespace mtb::ai::creative::prompt_v1
