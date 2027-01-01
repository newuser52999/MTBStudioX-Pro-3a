// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Local, bounded procedural generator previews; native reference path preserved.
#pragma once
#ifdef MTB_HM23_MESH
#include "mtb_h30_math.hpp"
#endif
#include "../mtb_shared_pool.hpp"
#include "mtb_weight_store.hpp"
#include "mtb_generator_weights.hpp"
#include "mtb_midpoint_runtime.hpp"
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mtb::ai::generators {
// Preserve the mesh contract: equality at the cutoff is valid.
// Only re-evaluate ambiguous offline normals with the shared router.
inline bool mesh_length_valid(const std::array<double,3>& n,double length) {
 if(!std::isfinite(length))return false;
#ifdef MTB_HM23_MESH
 namespace hm=mtb::ai::creative::h30;
 if(hm::active && std::abs(length-1e-12)<=16*std::numeric_limits<double>::epsilon()*1e-12){
  const double a[]{n[0],n[1],n[2],1e-12}, b[]{n[0],n[1],n[2],-1e-12};
  return hm::reduce(hm::h::Operation::Dot,a,4,b)>=0;
 }
#else
 (void)n;
#endif
 return length>=1e-12;
}
inline constexpr std::size_t output_budget=32u*1024u*1024u;
inline constexpr double query_tolerance=.004;
enum class Mode {Native,VerifiedStudent};
inline bool valid_mode(Mode m){return m==Mode::Native||m==Mode::VerifiedStudent;}
struct Evidence{
 std::size_t student_samples=0,native_samples=0;
 double max_accepted_error=0;
};
inline double checked(Head h,const Input& in,double candidate,Mode mode,Evidence& e){
 const double exact=reference(h,in);
 if(mode==Mode::VerifiedStudent&&std::isfinite(candidate)&&std::abs(candidate-exact)<=query_tolerance){
  ++e.student_samples;e.max_accepted_error=(std::max)(e.max_accepted_error,std::abs(candidate-exact));return candidate;
 }
 ++e.native_samples;return exact;
}
inline float unit(double x){return static_cast<float>(std::clamp(x,0.,1.));}
struct Image{bool ok=false;std::size_t width=0,height=0;std::vector<float> rgb;Evidence evidence;};
struct Video{bool ok=false;std::size_t width=0,height=0,frames=0;unsigned fps=0;std::vector<float> rgb;Evidence evidence;};
struct Stage{
 bool ok=false;std::size_t width=0,height=0;std::uint32_t spawn=0,exit=0;
 std::vector<float> terrain;std::vector<std::uint8_t> walkable;
 std::vector<std::uint32_t> route;Evidence evidence;
};
enum class Effect : std::uint8_t {Impact,Whoosh,Wind};
struct Audio{bool ok=false;unsigned sample_rate=0;std::vector<std::int16_t> mono_pcm;Evidence evidence;};
using Vec3=std::array<float,3>;
struct Mesh{bool ok=false;std::vector<Vec3> vertices,normals;std::vector<std::uint32_t> triangles;Evidence evidence;};

inline Image image(const Bank& bank,std::size_t width,std::size_t height,double style,double light,Mode mode=Mode::Native){
 Image out;if(width<2||height<2||width>512||height>512||!normalized(style)||!normalized(light)||!valid_mode(mode))return out;
 if(width>output_budget/(3*sizeof(float)*height))return out;
 out.width=width;out.height=height;out.rgb.resize(width*height*3);
 std::array<Field2,3> f{};if(mode==Mode::VerifiedStudent)for(unsigned c=0;c<3;++c)f[c]=condition2(bank[c],style,light);
 for(std::size_t y=0;y<height;++y)for(std::size_t x=0;x<width;++x){
  const Input in{x/double(width-1),y/double(height-1),style,light};
  for(unsigned c=0;c<3;++c){
   const auto head=static_cast<Head>(c);const double learned=mode==Mode::VerifiedStudent?f[c].evaluate(in[0],in[1]):0;
   out.rgb[(y*width+x)*3+c]=unit(checked(head,in,learned,mode,out.evidence));
  }
 }
 out.ok=true;return out;
}
inline Video video(const Bank& bank,std::size_t width,std::size_t height,std::size_t frames,unsigned fps,double style,double orbit,Mode mode=Mode::Native){
 Video out;
 if(width<2||height<2||width>256||height>256||frames<2||frames>48||fps<1||fps>60||
    !normalized(style)||!normalized(orbit)||!valid_mode(mode))return out;
 if(frames>output_budget/(3*sizeof(float)*width*height))return out;
 out.width=width;out.height=height;out.frames=frames;out.fps=fps;
 out.rgb.resize(frames*width*height*3);
 for(std::size_t n=0;n<frames;++n){
  // Continuous native orbit and brightness; phase wraps exactly at loop endpoint.
  const double phase=frames==2?pi*n:(n+1==frames?0:2*pi*n/(frames-1));
  const double cx=.32*orbit*std::cos(phase),cy=.32*orbit*std::sin(phase),pulse=.5+.5*std::cos(phase);
  std::array<Field2,3> f{};
  if(mode==Mode::VerifiedStudent)for(unsigned c=0;c<3;++c)f[c]=condition2(bank[3+c],pulse,style);
  for(std::size_t y=0;y<height;++y)for(std::size_t x=0;x<width;++x){
   const double u=(2*x/double(width-1)-1-cx)/1.32,v=(2*y/double(height-1)-1-cy)/1.32;
   const double r=std::clamp((u*u+v*v)*.5,0.,1.),wave=.5+.5*std::cos(2*u-1.4*v+1.2*style);
   const Input in{r,wave,pulse,style};
   for(unsigned c=0;c<3;++c){
    const auto h=static_cast<Head>(3+c);const double learned=mode==Mode::VerifiedStudent?f[c].evaluate(r,wave):0;
    out.rgb[((n*height+y)*width+x)*3+c]=unit(checked(h,in,learned,mode,out.evidence));
   }
  }
 }
 out.ok=true;return out;
}
template<class Fn>inline void neighbors(std::uint32_t p,std::size_t w,std::size_t h,Fn&& f){
 const auto x=p%w,y=p/w;
 if(x>0)f(p-1);
 if(x+1<w)f(p+1);
 if(y>0)f(p-static_cast<std::uint32_t>(w));
 if(y+1<h)f(p+static_cast<std::uint32_t>(w));
}
inline constexpr double max_route_slope=.12;
inline bool valid_stage(const Stage& s){
 if(s.width<8||s.height<8||s.width>128||s.height>128)return false;
 const auto n=s.width*s.height;
 if(s.terrain.size()!=n||s.walkable.size()!=n||s.spawn>=n||s.exit>=n||s.route.empty()||s.route.size()>n||
    s.route.front()!=s.spawn||s.route.back()!=s.exit)return false;
 if(!std::all_of(s.terrain.begin(),s.terrain.end(),[](float v){return normalized(v);}))return false;
 std::vector<std::uint8_t> seen(n,0);
 for(std::size_t i=0;i<s.route.size();++i){
  const auto p=s.route[i];if(p>=n||seen[p]||!s.walkable[p])return false;seen[p]=1;
  if(i){const auto q=s.route[i-1];bool adjacent=false;neighbors(q,s.width,s.height,[&](auto r){adjacent|=p==r;});
   if(!adjacent||std::abs(s.terrain[p]-s.terrain[q])>max_route_slope)return false;}
 }
 return true;
}
inline Stage stage(const Bank& bank,std::size_t w,std::size_t h,double style,double roughness,Mode mode=Mode::Native){
 Stage s;if(w<8||h<8||w>128||h>128||!normalized(style)||!normalized(roughness)||!valid_mode(mode))return s;
 const auto n=w*h;s.width=w;s.height=h;s.terrain.resize(n);s.walkable.assign(n,0);
 const auto k=static_cast<std::size_t>(Head::Terrain);Field2 f{};
 if(mode==Mode::VerifiedStudent)f=condition2(bank[k],style,roughness);
 for(std::size_t y=0;y<h;++y)for(std::size_t x=0;x<w;++x){
  const Input in{x/double(w-1),y/double(h-1),style,roughness};
  s.terrain[y*w+x]=unit(checked(Head::Terrain,in,mode==Mode::VerifiedStudent?f.evaluate(in[0],in[1]):0,mode,s.evidence));
 }
 // Native bounded route search: minimize elevation changes through the
 // learned height field, then carve a slope-safe original playable corridor.
 s.spawn=static_cast<std::uint32_t>((h/2)*w);s.exit=static_cast<std::uint32_t>((h/2)*w+w-1);
 using Node=std::pair<double,std::uint32_t>;std::priority_queue<Node,std::vector<Node>,std::greater<Node>> queue;
 std::vector<double> dist(n,std::numeric_limits<double>::infinity());
 std::vector<std::uint32_t> parent(n,static_cast<std::uint32_t>(n));
 dist[s.spawn]=0;queue.push({0,s.spawn});
 while(!queue.empty()){
  const auto top=queue.top();queue.pop();const auto p=top.second;if(top.first!=dist[p])continue;
  if(p==s.exit)break;
  neighbors(p,w,h,[&](auto q){
   const double cost=1+12*std::abs(s.terrain[p]-s.terrain[q])+.30*s.terrain[q];
   const double next=top.first+cost;if(next<dist[q]){dist[q]=next;parent[q]=p;queue.push({next,q});}
  });
 }
 if(!std::isfinite(dist[s.exit]))return {};
 for(auto p=s.exit;;p=parent[p]){
  if(p>=n||s.route.size()>=n)return {};
  s.route.push_back(p);if(p==s.spawn)break;
 }
 std::reverse(s.route.begin(),s.route.end());double sum=0;
 for(auto p:s.route)sum+=s.terrain[p];
 const auto level=static_cast<float>(sum/s.route.size());
 for(auto p:s.route)s.terrain[p]=level;
 for(std::uint32_t p=0;p<n;++p){
  bool gentle=false;neighbors(p,w,h,[&](auto q){gentle|=std::abs(s.terrain[p]-s.terrain[q])<=max_route_slope;});
  s.walkable[p]=gentle?1:0;
 }
 for(auto p:s.route)s.walkable[p]=1;
 s.ok=valid_stage(s);if(!s.ok)return {};return s;
}
inline Audio audio(const Bank& bank,Effect effect,unsigned sample_rate,double seconds,double intensity,double variation,std::uint64_t seed,Mode mode=Mode::Native){
 Audio out;if(effect>Effect::Wind||sample_rate<8000||sample_rate>48000||!std::isfinite(seconds)||seconds<.05||seconds>4||
    !normalized(intensity)||!normalized(variation)||!valid_mode(mode))return out;
 const auto count=static_cast<std::size_t>(std::lround(seconds*sample_rate));if(count<2||count>192000)return out;
 out.sample_rate=sample_rate;out.mono_pcm.resize(count);
 const auto head=static_cast<Head>(static_cast<unsigned>(Head::Impact)+static_cast<unsigned>(effect));
 const double color=random_unit(seed);Field1 f{};
 if(mode==Mode::VerifiedStudent)f=condition1(bank[static_cast<std::size_t>(head)],intensity,variation,color);
 double filtered=0;
 for(std::size_t i=0;i<count;++i){
  const double t=i/double(count-1),wall=i/double(sample_rate);
  const Input in{t,intensity,variation,color};const double env=std::clamp(checked(head,in,mode==Mode::VerifiedStudent?f.evaluate(t):0,mode,out.evidence),0.,1.);
  const double noise=2*random_unit(seed)-1,alpha=.025+.25*variation;
  filtered+=alpha*(noise-filtered);
  double sound=0;
  // Original nonmusical Foley/SFX synthesis: inharmonic transients or filtered noise.
  if(effect==Effect::Impact){
   sound=.38*std::sin(2*pi*(58+37*variation)*wall)+.23*std::sin(2*pi*173*wall)+.32*noise;
  }else if(effect==Effect::Whoosh)sound=.72*filtered+.22*noise;
  else sound=.85*filtered+.10*noise;
  const double fade=(std::min)(1.,(std::min)(t/.015,(1-t)/.025));
  const double value=std::clamp(env*sound*intensity*fade,-1.,1.);
  out.mono_pcm[i]=static_cast<std::int16_t>(std::lround(32767*value));
 }
 out.ok=true;return out;
}
inline std::array<double,3> face_normal(const Vec3& a,const Vec3& b,const Vec3& c){
 const double u0=b[0]-a[0],u1=b[1]-a[1],u2=b[2]-a[2];
 const double v0=c[0]-a[0],v1=c[1]-a[1],v2=c[2]-a[2];
 return {u1*v2-u2*v1,u2*v0-u0*v2,u0*v1-u1*v0};
}
inline Mesh mesh(const Bank& bank,unsigned rings,unsigned segments,double style,Mode mode=Mode::Native){
 Mesh out;if(rings<6||rings>96||segments<8||segments>128||!normalized(style)||!valid_mode(mode))return out;
 out.vertices.reserve(2+(rings-1)*segments);out.triangles.reserve(6*(rings-1)*segments);
 const auto vertex=[&](double x,double y,double z){
  const Input in{std::clamp((x+1)*.5,0.,1.),std::clamp((y+1)*.5,0.,1.),std::clamp((z+1)*.5,0.,1.),style};
  const auto head=Head::Radius;const double learned=mode==Mode::VerifiedStudent?predict(bank[static_cast<std::size_t>(head)],in):0;
  const double r=std::clamp(checked(head,in,learned,mode,out.evidence),.25,1.3);
  out.vertices.push_back({static_cast<float>(r*x),static_cast<float>(r*y),static_cast<float>(r*z)});
 };
 vertex(0,1,0);
 for(unsigned i=1;i<rings;++i){const double phi=pi*i/rings;
  for(unsigned j=0;j<segments;++j){const double theta=2*pi*j/segments;
   vertex(std::sin(phi)*std::cos(theta),std::cos(phi),std::sin(phi)*std::sin(theta));}
 }
 vertex(0,-1,0);
 const auto south=static_cast<std::uint32_t>(out.vertices.size()-1);
 const auto index=[&](unsigned row,unsigned col){return static_cast<std::uint32_t>(1+row*segments+col%segments);};
 const auto tri=[&](std::uint32_t a,std::uint32_t b,std::uint32_t c){
  const auto n=face_normal(out.vertices[a],out.vertices[b],out.vertices[c]);const auto& v=out.vertices[a];
  if(n[0]*v[0]+n[1]*v[1]+n[2]*v[2]<0)std::swap(b,c);
  out.triangles.insert(out.triangles.end(),{a,b,c});
 };
 for(unsigned j=0;j<segments;++j)tri(0,index(0,j),index(0,j+1));
 for(unsigned i=0;i+1<rings-1;++i)for(unsigned j=0;j<segments;++j){
  const auto a=index(i,j),b=index(i,j+1),c=index(i+1,j),d=index(i+1,j+1);
  tri(a,c,b);tri(b,c,d);
 }
 for(unsigned j=0;j<segments;++j)tri(south,index(rings-2,j+1),index(rings-2,j));
 std::vector<std::array<double,3>> accum(out.vertices.size());
 for(std::size_t i=0;i<out.triangles.size();i+=3){
  const auto a=out.triangles[i],b=out.triangles[i+1],c=out.triangles[i+2];
  const auto n=face_normal(out.vertices[a],out.vertices[b],out.vertices[c]);
  const double length=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);if(!mesh_length_valid(n,length))return {};
  for(auto p:{a,b,c})for(unsigned k=0;k<3;++k)accum[p][k]+=n[k];
 }
 out.normals.reserve(out.vertices.size());
 for(const auto& n:accum){const double l=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);if(!mesh_length_valid(n,l))return {};
  out.normals.push_back({static_cast<float>(n[0]/l),static_cast<float>(n[1]/l),static_cast<float>(n[2]/l)});}
 out.ok=true;return out;
}

struct Command{bool ok=false;std::string text;};
class Runtime{
 struct State{weights::Store store;std::mutex mutex;PackedBank bank=shipped_weights;std::uint64_t revision=1;};
 std::shared_ptr<State> state_=mtb::memory::creative_model<State>();
friend class ::mtb::ai::weights::Store;
public:
 bool bind_weights(const std::filesystem::path& root){return state_->store.bind(*this,root,"fields-v2.bin");}
 std::string weight_status()const{return state_->store.status();}

 PackedBank packed()const{std::lock_guard<std::mutex> lock(state_->mutex);return state_->bank;}
 Bank snapshot()const{Bank current{};unpack(packed(),current);return current;}
 std::uint64_t revision()const{std::lock_guard<std::mutex> lock(state_->mutex);return state_->revision;}
 TrainReport retrain(bool consent){
  if(!consent)return {};
  TrainReport report{};
  if(!state_->store.update(*this,[&](Runtime& trial){
    report=trial.retrain_memory(true);
    return report.valid;
  }))return {};
  return report;
 }
private:
 TrainReport retrain_memory(bool consent){
  if(!consent)return {};
  Bank candidate{};auto report=train(candidate);if(!report.valid)return report;
  std::lock_guard<std::mutex> lock(state_->mutex);
  Bank current{};
  if(!unpack(state_->bank,current))return {};
  for(std::size_t i=0;i<head_count;++i){
   const auto prior=validate(static_cast<Head>(i),current[i]);const auto& next=report.metrics[i];
   if(next.max_error<=prior.max_error&&next.rmse<=prior.rmse)current[i]=candidate[i];
   else report.metrics[i]=prior;
  }
  PackedBank next{};
  if(!pack(current,next))return {};
  if(next!=state_->bank){state_->bank=next;++state_->revision;}
  return report;
 }
public:
 Image image_preview(std::size_t w,std::size_t h,double style,double light,Mode m=Mode::Native)const{return image(snapshot(),w,h,style,light,m);}
 Video video_preview(std::size_t w,std::size_t h,std::size_t n,unsigned fps,double style,double orbit,Mode m=Mode::Native)const{return video(snapshot(),w,h,n,fps,style,orbit,m);}
 Midpoint video_midpoint(const std::vector<float>& first,const std::vector<float>& second,std::size_t w,std::size_t h,
      double dx,double dy,bool use_student=false)const{return interpolate_midpoint(first,second,w,h,dx,dy,use_student);}
 Stage stage_preview(std::size_t w,std::size_t h,double style,double roughness,Mode m=Mode::Native)const{return stage(snapshot(),w,h,style,roughness,m);}
 Audio audio_preview(Effect e,unsigned rate,double seconds,double intensity,double variation,std::uint64_t seed,Mode m=Mode::Native)const{return audio(snapshot(),e,rate,seconds,intensity,variation,seed,m);}
 Mesh mesh_preview(unsigned rings,unsigned slices,double style,Mode m=Mode::Native)const{return mesh(snapshot(),rings,slices,style,m);}
 // Validated portable coefficient checkpoint. Also used by the local profile store.
 using Checkpoint=std::vector<std::uint8_t>;
 static_assert(sizeof(double)==8&&std::numeric_limits<double>::is_iec559,"binary64 required");
 static constexpr std::size_t checkpoint_bytes=8+sizeof(PackedBank)+8;
 static std::uint64_t checksum(const Checkpoint& data,std::size_t n){std::uint64_t h=14695981039346656037ull;
  for(std::size_t i=0;i<n;++i){h^=data[i];h*=1099511628211ull;}return h;}
 static constexpr std::array<std::uint8_t,8> magic{'M','T','B','G','E','N',2,0};
 Checkpoint export_checkpoint()const{
  const auto bank=packed();
  Checkpoint out(checkpoint_bytes);
  std::copy(magic.begin(),magic.end(),out.begin());
  std::copy(bank.begin(),bank.end(),out.begin()+8);
  const auto h=checksum(out,checkpoint_bytes-8);
  for(unsigned i=0;i<8;++i)out[checkpoint_bytes-8+i]=static_cast<std::uint8_t>(h>>(8*i));
  return out;
 }
 bool import_checkpoint(const Checkpoint& data,bool consent){
  if(!consent || data.size()!=checkpoint_bytes)return false;
  return state_->store.update(*this,[&](Runtime& trial){return trial.import_memory(data,true);});
 }
private:
 bool import_memory(const Checkpoint& data,bool consent){
  if(!consent||data.size()!=checkpoint_bytes||!std::equal(magic.begin(),magic.end(),data.begin()))return false;
  const auto sum=checksum(data,checkpoint_bytes-8);
  for(unsigned i=0;i<8;++i)if(data[checkpoint_bytes-8+i]!=static_cast<std::uint8_t>(sum>>(8*i)))return false;
  PackedBank packed_candidate{};std::copy(data.begin()+8,data.end()-8,packed_candidate.begin());
  Bank candidate{},current{};
  if(!unpack(packed_candidate,candidate))return false;
  std::lock_guard<std::mutex> lock(state_->mutex);
  if(!unpack(state_->bank,current))return false;
  for(std::size_t i=0;i<head_count;++i){
   const auto h=static_cast<Head>(i);
   const auto prior=validate(h,current[i]),next=validate(h,candidate[i]);
   if(!acceptable(next)||next.max_error>prior.max_error||next.rmse>prior.rmse)return false;
  }
  if(packed_candidate!=state_->bank){state_->bank=packed_candidate;++state_->revision;}
  return true;
 }
public:
 static bool is_command(std::string_view p){
  // Reserve the entire namespace even on malformed input. Never send it to a provider.
  const auto first=p.find_first_not_of(" \t\r\n\v\f");
  if(first==std::string_view::npos)return false;
  p.remove_prefix(first);
  constexpr std::string_view tag="/mtb-generators";
  if(p.size()<tag.size())return false;
  for(std::size_t i=0;i<tag.size();++i){
   const char ch=p[i];
   if((ch>='A'&&ch<='Z'?ch+('a'-'A'):ch)!=tag[i])return false;
  }
  return true;
 }
 Command command(const std::string& p){
  if(p=="/mtb-generators"||p=="/mtb-generators status")return {true,"MTB Learning Core: five procedural generator previews, 11 trained heads, "+
    std::to_string(sizeof(PackedBank)+sizeof(midpoint_coefficients))+" learned bytes including video midpoint; local reference teacher, revision "+std::to_string(revision())+". Try /mtb-generators export or /mtb-generators train."+weight_status()};
  if(p=="/mtb-generators train"){const auto r=retrain(true);return {r.valid,std::string(r.valid?"MTB generator reference training and 29,403 validation checks passed.":"Generator update failed; prior weights retained.")+weight_status()};}
  return {false,"MTB generator command invalid. Use status, train or export."};
 }
};
} // namespace mtb::ai::generators
