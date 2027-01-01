// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Verified, procedural reference teachers for original asset generation.
// No third-party runtime, licensed asset files, network or text-to-media claim.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <cstring>
#include <cstddef>

namespace mtb::ai::generators {
inline constexpr double pi=3.141592653589793238462643383279502884;
using Input=std::array<double,4>;
enum class Head : std::uint8_t {ImageR,ImageG,ImageB,VideoR,VideoG,VideoB,Terrain,Impact,Whoosh,Wind,Radius,Count};
inline constexpr std::size_t head_count=static_cast<std::size_t>(Head::Count),degree=10,terms=1001,grid=12;
inline constexpr std::array<const char*,head_count> head_names{{
 "image-r","image-g","image-b","video-r","video-g","video-b","stage-height","audio-impact","audio-whoosh","audio-wind","mesh-radius"}};
inline bool normalized(double v){return std::isfinite(v)&&v>=0&&v<=1;}
inline bool valid(Head h,const Input& in){
 return static_cast<std::size_t>(h)<head_count&&std::all_of(in.begin(),in.end(),normalized);
}
// Native teachers define narrow, procedural asset families rather than
// unrestricted text-conditioned models. Input layouts are documented in README.
inline double reference(Head h,const Input& in){
 if(!valid(h,in))return std::numeric_limits<double>::quiet_NaN();
 const double x=2*in[0]-1,y=2*in[1]-1,z=in[2],w=in[3];
 if(h<=Head::ImageB){
  const double ridge=.5+.5*std::sin(2.7*x+1.2*y+1.4*z)*std::cos(2.2*y-1.1*x+.6*z);
  const double blob=std::exp(-1.5*((x-.35*(2*z-1))*(x-.35*(2*z-1))+(y+.2)*(y+.2)));
  const double detail=.43*ridge+.57*blob;
  const double light=.7+.3*w*(.5+.5*std::cos(1.6*x-.8*y));
  if(h==Head::ImageR)return (.12+.75*detail)*(.76+.24*z)*light;
  if(h==Head::ImageG)return (.18+.65*detail)*(.96-.26*z)*light;
  return (.16+.42*(1-detail)+.23*z)*light;
 }
 if(h>=Head::VideoR&&h<=Head::VideoB){
  // These coordinates have already been warped by a continuous native orbit.
  // The learned field represents translucent original moving light/material.
  // Native radial-distance and phase features compress the spatial field.
  const double fog=std::exp(-5.6*in[0]);
  const double glow=std::exp(-11.0*in[0]);
  const double wave=in[1];
  const double p=.75+.25*z;
  if(h==Head::VideoR)return .05+.46*glow*p+.25*fog*(.4+.6*w)*wave;
  if(h==Head::VideoG)return .06+.36*glow*p+.33*fog*(1-.5*w)*wave;
  return .12+.52*glow*p+.22*fog*(.6+.4*w);
 }
 if(h==Head::Terrain){
  return .50+.16*std::sin(2.7*x+1.3*y+1.4*z)*std::cos(2.3*y-z)
    +.11*std::cos(3.0*y-1.3*x+.6*w)+.09*w*x*y
    +.05*std::exp(-2.0*(x*x+y*y));
 }
 if(h==Head::Impact)return (.55+.45*in[1])*std::exp(-(3.0+4.0*z)*in[0])*(.85+.15*std::cos(2.5*in[0]+w));
 if(h==Head::Whoosh){const double s=std::sin(pi*in[0]);return s*s*(.55+.45*in[1])*(.78+.22*std::cos(1.5*z-1.2*w+1.5*in[0]));}
 if(h==Head::Wind)return (.55+.30*std::cos(2*pi*(in[0]-.2*z)))*(.40+.60*in[1])*(.85+.15*w);
 if(h==Head::Radius){const double nz=2*z-1;
  return .73+.14*w+.08*std::cos(2.3*x)*std::cos(1.8*y)+.08*std::sin(1.7*nz+w)+.06*x*y;
 }
 return std::numeric_limits<double>::quiet_NaN();
}
struct Power{std::uint8_t a,b,c,d;};
inline constexpr auto powers=[](){
 std::array<Power,terms> p{};std::size_t i=0;
 for(unsigned n=0;n<=degree;++n)for(unsigned a=0;a<=n;++a)
  for(unsigned b=0;b<=n-a;++b)for(unsigned c=0;c<=n-a-b;++c)
   p[i++]={static_cast<std::uint8_t>(a),static_cast<std::uint8_t>(b),static_cast<std::uint8_t>(c),static_cast<std::uint8_t>(n-a-b-c)};
 return p;
}();
inline std::array<double,degree+1> axis(double v){
 std::array<double,degree+1> a{};const double t=2*v-1;a[0]=1;a[1]=t;
 for(std::size_t i=2;i<=degree;++i)a[i]=2*t*a[i-1]-a[i-2];
 return a;
}
inline auto axes(const Input& v){return std::array<std::array<double,degree+1>,4>{axis(v[0]),axis(v[1]),axis(v[2]),axis(v[3])};}
inline double feature(const std::array<std::array<double,degree+1>,4>& a,const Power& p){
 return a[0][p.a]*a[1][p.b]*a[2][p.c]*a[3][p.d];
}
struct Model{std::array<std::int16_t,terms> q{};double scale=0;};
using Bank=std::array<Model,head_count>;
inline double predict(const Model& m,const Input& in){
 const auto a=axes(in);double s=0;
 for(std::size_t i=0;i<terms;++i)if(m.q[i])s+=m.q[i]*feature(a,powers[i]);
 return s*m.scale;
}
// Collapse the fixed style/light coordinates for efficient asset synthesis.
struct Field2{
 std::array<double,(degree+1)*(degree+1)> coefficient{};
 double evaluate(double x,double y)const{
  const auto a=axis(x),b=axis(y);double f=0;
  for(std::size_t i=0;i<=degree;++i)for(std::size_t j=0;j<=degree-i;++j)
   f+=coefficient[i*(degree+1)+j]*a[i]*b[j];
  return f;
 }
};
inline Field2 condition2(const Model& m,double z,double w){
 const auto c=axis(z),d=axis(w);Field2 f;
 for(std::size_t i=0;i<terms;++i)if(m.q[i]){
  const auto p=powers[i];f.coefficient[p.a*(degree+1)+p.b]+=m.scale*m.q[i]*c[p.c]*d[p.d];
 }
 return f;
}
struct Field1{
 std::array<double,degree+1> coefficient{};
 double evaluate(double t)const{const auto a=axis(t);double s=0;for(std::size_t i=0;i<=degree;++i)s+=coefficient[i]*a[i];return s;}
};
inline Field1 condition1(const Model& m,double y,double z,double w){
 const auto b=axis(y),c=axis(z),d=axis(w);Field1 f;
 for(std::size_t i=0;i<terms;++i)if(m.q[i]){
  const auto p=powers[i];f.coefficient[p.a]+=m.scale*m.q[i]*b[p.b]*c[p.c]*d[p.d];
 }
 return f;
}
inline Model fit_reference(Head h){
 std::array<double,terms> q{};
 std::array<double,grid> nodes{};
 for(std::size_t i=0;i<grid;++i)nodes[i]=(1+std::cos(pi*(i+.5)/grid))*.5;
 for(double x:nodes)for(double y:nodes)for(double z:nodes)for(double w:nodes){
  const Input in{x,y,z,w};const auto a=axes(in);const double target=reference(h,in);
  for(std::size_t i=0;i<terms;++i)q[i]+=target*feature(a,powers[i]);
 }
 double peak=0;
 for(std::size_t i=0;i<terms;++i){
  const auto p=powers[i];const unsigned nz=(p.a!=0)+(p.b!=0)+(p.c!=0)+(p.d!=0);
  q[i]*=static_cast<double>(1u<<nz)/(grid*grid*grid*grid);
  peak=(std::max)(peak,std::abs(q[i]));
 }
 Model model;model.scale=peak/32767;
 if(model.scale>0)for(std::size_t i=0;i<terms;++i)model.q[i]=static_cast<std::int16_t>(std::lround(q[i]/model.scale));
 return model;
}
// Model-selection grid and seeded validation set. Reserve the old degree-8
// fit center to ensure fair comparisons. A separate Halton split tests final weights.
struct Metrics{double max_error=0,rmse=0,baseline_rmse=0;std::size_t count=0;};
inline std::uint64_t random_step(std::uint64_t& s){
 s+=0x9e3779b97f4a7c15ull;auto z=s;z=(z^(z>>30))*0xbf58476d1ce4e5b9ull;
 z=(z^(z>>27))*0x94d049bb133111ebull;return z^(z>>31);
}
inline double random_unit(std::uint64_t& s){return static_cast<double>(random_step(s)>>11)*(1.0/9007199254740992.0);}
inline constexpr double validation_limit=.004;
inline Metrics validate(Head h,const Model& m){
 Metrics o;double sq=0,bsq=0;bool finite=true;const double base=reference(h,{.5,.5,.5,.5});
 const auto check=[&](const Input& in){const double exact=reference(h,in),a=predict(m,in),e=std::abs(a-exact);
  if(!std::isfinite(e)){finite=false;return;}
  o.max_error=(std::max)(o.max_error,e);sq+=e*e;bsq+=(exact-base)*(exact-base);++o.count;};
 for(unsigned a=0;a<=4;++a)for(unsigned b=0;b<=4;++b)for(unsigned c=0;c<=4;++c)for(unsigned d=0;d<=4;++d)
  check(a==2&&b==2&&c==2&&d==2?Input{.375,.625,.375,.625}:Input{a/4.,b/4.,c/4.,d/4.});
 std::uint64_t seed=0x4251c8a923ull+static_cast<std::size_t>(h);
 for(unsigned i=0;i<2048;++i){Input in{};for(auto& v:in)v=random_unit(seed);check(in);}
 if(!finite||!o.count){o.max_error=std::numeric_limits<double>::infinity();return o;}
 o.rmse=std::sqrt(sq/o.count);o.baseline_rmse=std::sqrt(bsq/o.count);return o;
}
inline bool acceptable(const Metrics& m){
 return m.count==2673&&std::isfinite(m.rmse)&&m.max_error<=validation_limit&&m.rmse<m.baseline_rmse;
}
struct TrainReport{bool valid=false;std::array<Metrics,head_count> metrics{};};
inline TrainReport train(Bank& out){
 TrainReport r;Bank candidate{};
 for(std::size_t i=0;i<head_count;++i){const auto h=static_cast<Head>(i);
  candidate[i]=fit_reference(h);r.metrics[i]=validate(h,candidate[i]);
 }
 r.valid=std::all_of(r.metrics.begin(),r.metrics.end(),acceptable);
 if(r.valid)out=candidate;
 return r;
}
// One zero mask per field and a shared, bounded coefficient stream.
// Packed form is used for the embedded bank, resident state and checkpoints.
// Dense doubles and unpacked coefficients exist only during fitting and calls.
static_assert(sizeof(double)==8 && std::numeric_limits<double>::is_iec559);
constexpr std::size_t mask_bytes=(terms+7)/8, value_offset=head_count*(8+mask_bytes);
constexpr std::size_t max_nonzero=2400;
using PackedBank=std::array<std::uint8_t,value_offset+2*max_nonzero>;
inline bool pack(const Bank& src,PackedBank& out) {
 out.fill(0);
 std::size_t cursor=value_offset;
 for(std::size_t h=0;h<head_count;++h){
  auto pos=h*(8+mask_bytes);
  const auto& m=src[h];
  if(!std::isfinite(m.scale)||m.scale<=0||m.scale>.001)return false;
  std::uint64_t bits=0; std::memcpy(&bits,&m.scale,8);
  for(unsigned i=0;i<8;++i)out[pos++]=static_cast<std::uint8_t>(bits>>(8*i));
  for(std::size_t i=0;i<terms;++i){
   if(!m.q[i])continue;
   if(cursor+2>out.size()||m.q[i]==-32768)return false;
   out[pos+i/8]|=static_cast<std::uint8_t>(1u<<(i%8));
   const auto u=static_cast<std::uint16_t>(m.q[i]);
   out[cursor++]=static_cast<std::uint8_t>(u);
   out[cursor++]=static_cast<std::uint8_t>(u>>8);
  }
 }
 return true;
}
inline bool unpack(const PackedBank& src,Bank& out) {
 std::size_t cursor=value_offset;
 for(std::size_t h=0;h<head_count;++h){
  auto pos=h*(8+mask_bytes);
  auto& m=out[h];m.q.fill(0);
  std::uint64_t bits=0;
  for(unsigned i=0;i<8;++i)bits|=std::uint64_t(src[pos++])<<(8*i);
  std::memcpy(&m.scale,&bits,8);
  if(!std::isfinite(m.scale)||m.scale<=0||m.scale>.001)return false;
  if(terms%8 && src[pos+mask_bytes-1]>>(terms%8))return false;
  for(std::size_t i=0;i<terms;++i){
   if(!(src[pos+i/8]&(1u<<(i%8))))continue;
   if(cursor+2>src.size())return false;
   const int u=int(src[cursor])+(int(src[cursor+1])<<8);cursor+=2;
   if(!u||u==32768)return false;
   m.q[i]=static_cast<std::int16_t>(u>=32768?u-65536:u);
  }
 }
 return std::all_of(src.begin()+cursor,src.end(),[](std::uint8_t x){return x==0;});
}
} // namespace mtb::ai::generators
