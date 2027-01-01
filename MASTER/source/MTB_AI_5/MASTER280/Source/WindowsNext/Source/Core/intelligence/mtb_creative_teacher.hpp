// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Compact independently implemented response-function distillation for creative assets.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace mtb::ai::creative {
inline constexpr double pi=3.141592653589793238462643383279502884;
using Input=std::array<double,3>;
inline bool valid(double x){return std::isfinite(x)&&x>=0&&x<=1;}
enum class Head : std::uint8_t {Height,Roughness,Occlusion,Fog,Shade,Elevation,RouteCost,Decay,Air,Distance,Radius,Detail,Count};
inline constexpr std::size_t heads=static_cast<std::size_t>(Head::Count),degree=7,terms=120,grid=8;
inline constexpr std::array<const char*,heads> names{{"material-height","material-roughness","material-ao","video-fog","video-shade","stage-elevation","stage-route-cost","sfx-decay","sfx-air","sfx-distance","mesh-radius","mesh-detail"}};
inline double reference(Head h,const Input& in){
 if(static_cast<std::size_t>(h)>=heads||!std::all_of(in.begin(),in.end(),valid))return std::numeric_limits<double>::quiet_NaN();
 const double a=in[0],b=in[1],c=in[2];
 switch(h){
 case Head::Height:return .15+.65*(.72*a+.28*b)+.10*c*std::sin(pi*a)*std::cos(pi*b);
 case Head::Roughness:return .12+.72*(.65*a+.35*b)*(.5+.5*c)+.08*c;
 case Head::Occlusion:return std::exp(-1.8*a*b-.35*c);
 case Head::Fog:return std::exp(-(1+2.0*c)*a)*(.76+.24*b);
 case Head::Shade:return (.12+.88*a/(.4+.6*a))*(.60+.40*b)*(1-.18*c);
 // Narrow total elevation interval ensures adjacent collision tiles remain traversable.
 case Head::Elevation:return .48+.055*(2*a-1)+.025*b*c;
 // Cost remains strictly positive. Walkability is governed by native occupancy.
 case Head::RouteCost:return 1+2.0*a*a+.6*b*c+.2*std::sin(pi*b)*c;
 case Head::Decay:return std::exp(-(2+5*b)*a)*(.65+.35*c);
 case Head::Air:{const auto s=std::sin(pi*a);return s*s*(.55+.45*b)*(.80+.2*std::cos(pi*c*a));}
 case Head::Distance:return (.55+.45*c)/(1+2*a*a+1.2*b);
 // Native direction features encode superquadric/lathe families before inference.
 case Head::Radius:return .73+.27*(1-a)*b+.065*std::cos(pi*c)*b;
 case Head::Detail:return .06*b*std::sin(pi*(2*a-1))*(.55+.45*c);
 default:return std::numeric_limits<double>::quiet_NaN();
 }
}
struct Power{unsigned a,b,c;};
inline constexpr auto powers=[](){std::array<Power,terms> v{};std::size_t i=0;
 for(unsigned n=0;n<=degree;++n)for(unsigned a=0;a<=n;++a)for(unsigned b=0;b<=n-a;++b)v[i++]={a,b,n-a-b};
 return v;}();
inline auto axis(double x){std::array<double,degree+1> a{};a[0]=1;a[1]=2*x-1;
 for(std::size_t i=2;i<=degree;++i)a[i]=2*a[1]*a[i-1]-a[i-2];return a;}
inline auto basis(const Input& v){const auto a=axis(v[0]),b=axis(v[1]),c=axis(v[2]);std::array<double,terms> out{};
 for(std::size_t i=0;i<terms;++i){const auto p=powers[i];out[i]=a[p.a]*b[p.b]*c[p.c];}return out;}
struct Model{std::array<std::int16_t,terms> q{};double scale=0;};
using Bank=std::array<Model,heads>;
inline double predict(const Model& m,const Input& v){const auto a=axis(v[0]),b=axis(v[1]),c=axis(v[2]);double sum=0;
 for(std::size_t i=0;i<terms;++i)if(m.q[i]){const auto p=powers[i];sum+=m.q[i]*a[p.a]*b[p.b]*c[p.c];}return sum*m.scale;}
struct Curve{std::array<double,degree+1> q{};double at(double x)const{const auto a=axis(x);double sum=0;
 for(std::size_t i=0;i<=degree;++i)sum+=q[i]*a[i];return sum;}};
inline Curve condition1(const Model& m,double y,double z){
 Curve q;const auto b=axis(y),c=axis(z);for(std::size_t i=0;i<terms;++i)if(m.q[i]){
  const auto p=powers[i];q.q[p.a]+=m.scale*m.q[i]*b[p.b]*c[p.c];}return q;}
inline std::uint64_t step(std::uint64_t& state){state+=0x9e3779b97f4a7c15ull;auto z=state;z=(z^(z>>30))*0xbf58476d1ce4e5b9ull;z=(z^(z>>27))*0x94d049bb133111ebull;return z^(z>>31);}
inline double random01(std::uint64_t& s){return (step(s)>>11)*(1.0/9007199254740992.0);}
inline Model fit(Head h){
 std::array<double,terms> w{};std::array<double,grid> nodes{};
 for(unsigned i=0;i<grid;++i)nodes[i]=.5*(1+std::cos(pi*(i+.5)/grid));
 for(double a:nodes)for(double b:nodes)for(double c:nodes){const Input in{a,b,c};const auto f=basis(in);const auto ref=reference(h,in);
  for(std::size_t i=0;i<terms;++i)w[i]+=ref*f[i];}
 double peak=0;for(std::size_t i=0;i<terms;++i){const auto p=powers[i];const unsigned nz=(p.a!=0)+(p.b!=0)+(p.c!=0);
  w[i]*=static_cast<double>(1u<<nz)/(grid*grid*grid);peak=(std::max)(peak,std::abs(w[i]));}
 Model q;q.scale=peak/32767;for(std::size_t i=0;i<terms;++i)q.q[i]=static_cast<std::int16_t>(std::lround(w[i]/q.scale));return q;
}
struct Metrics{std::size_t count=0;double max_error=0,rmse=0,baseline=0;};
inline Metrics validate(Head h,const Model& q){
 Metrics r;double sum=0,base=0;const auto c=reference(h,{.5,.5,.5});
 const auto check=[&](const Input& v){const auto t=reference(h,v),p=predict(q,v);const double e=std::abs(t-p);
  if(!std::isfinite(e)){r.max_error=std::numeric_limits<double>::infinity();return;}
  ++r.count;r.max_error=(std::max)(r.max_error,e);sum+=e*e;base+=(t-c)*(t-c);};
 for(unsigned i=0;i<=8;++i)for(unsigned j=0;j<=8;++j)for(unsigned k=0;k<=8;++k)check({i/8.,j/8.,k/8.});
 std::uint64_t seed=0x4ad3328f+static_cast<unsigned>(h);
 for(unsigned i=0;i<2048;++i)check({random01(seed),random01(seed),random01(seed)});
 r.rmse=std::sqrt(sum/(std::max)(std::size_t{1},r.count));r.baseline=std::sqrt(base/(std::max)(std::size_t{1},r.count));return r;
}
inline constexpr double tolerance=.006;
inline bool acceptable(const Metrics& r){return r.count==2777&&std::isfinite(r.rmse)&&r.max_error<=tolerance&&r.rmse<r.baseline;}
struct Report{bool accepted=false;std::array<Metrics,heads> metrics{};};
inline Report train(Bank& bank){Report r;Bank candidate{};
 for(std::size_t i=0;i<heads;++i){auto h=static_cast<Head>(i);candidate[i]=fit(h);r.metrics[i]=validate(h,candidate[i]);}
 r.accepted=std::all_of(r.metrics.begin(),r.metrics.end(),acceptable);if(r.accepted)bank=candidate;return r;}
} // namespace mtb::ai::creative
