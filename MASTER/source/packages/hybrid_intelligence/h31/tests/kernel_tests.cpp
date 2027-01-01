// © 2026 MTBSTUDIOX. Test-only H3.0 baselines. No production duplication.
#include "mtb_prompt_v1.hpp"
#include "mtb_character_surface.hpp"
#include "mtb_specialist_dispatch.hpp"
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>
namespace c=mtb::ai::creative;
namespace h=c::h30;
namespace d=c::dispatch;
static void need(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
static bool wrong(const MtbSpecialistInput&,MtbSpecialistOutput& o){o.values[0]=100.;return true;}
static bool good(const MtbSpecialistInput&,MtbSpecialistOutput& o){o.values[0]=1.;return true;}
static bool invalid(const MtbSpecialistInput&,MtbSpecialistOutput& o){o.values[0]=std::numeric_limits<double>::quiet_NaN();return true;}
static double old_ggx(c::V3 n,c::V3 l,c::V3 v,double rough){
 const double nl=std::clamp(c::dot(n,l),0.,1.),nv=std::clamp(c::dot(n,v),0.,1.);
 if(nl<=0||nv<=0)return 0.;
 const auto h=c::normal(c::add(l,v));
 const double nh=std::clamp(c::dot(n,h),0.,1.),vh=std::clamp(c::dot(v,h),0.,1.);
 const double a=std::clamp(rough,.08,1.),a2=a*a*a*a;
 const double d0=nh*nh*(a2-1)+1,d=a2/(c::pi*d0*d0);
 const auto g=[&](double x){return 2*x/(x+std::sqrt(a2+(1-a2)*x*x));};
 return d*g(nl)*g(nv)*(.04+.96*std::pow(1-vh,5))/(4*nl*nv);
}
static double old_visibility(c::V3 pos,c::V3 n,c::V3 light,const std::array<c::Sphere,3>& scene,int id){
 const auto tangent=c::normal(c::cross(light,std::abs(light[1])<.9?c::V3{0,1,0}:c::V3{1,0,0}));
 const auto bitangent=c::cross(light,tangent);const auto origin=c::add(pos,c::mul(n,.001));
 double value=0;
 for(auto x:c::disk_light_samples){
  const auto ray=c::normal(c::add(light,c::mul(c::add(c::mul(tangent,x.x),c::mul(bitangent,x.y)),.09)));
  bool blocked=false;for(unsigned j=0;j<scene.size();++j)if(int(j)!=id&&std::isfinite(c::hit_sphere(origin,ray,scene[j]))){blocked=true;break;}
  if(!blocked)value+=x.weight;
 }
 return std::clamp(value,0.,1.);
}
int main(){
 // Synthetic cancellation demonstrates improved accuracy independent of trained weights.
 std::array<double,17> x{};x[0]=1e16;x[1]=1.;x[2]=-1e16;
 std::array<double,1> scales{1.};std::array<std::array<int,17>,1> weights{};weights[0][0]=weights[0][1]=weights[0][2]=1;
 const auto old=d::rows<1>(x,scales,weights,0,false)[0];need(old==0.,"unscoped regression fixture");
 h::Counters count{};{
  h::Scope scope(count);
  need(d::rows<1>(x,scales,weights,0,false)[0]==1.,"guarded specialist cancellation");
  d::backend.store(wrong);need(d::rows<1>(x,scales,weights)[0]==1.,"wrong optional backend fallback");
  d::backend.store(invalid);need(d::rows<1>(x,scales,weights)[0]==1.,"nonfinite optional backend fallback");
  d::backend.store(good);need(d::rows<1>(x,scales,weights)[0]==1.,"qualified fixture parity");
  d::backend.store(nullptr);
  need(d::fallbacks.load()==2&&d::completed.load()==1,"backend receipts");
  need(count.exact>=4&&count.rejected==0,"existing exact escalation");
  using c::character_v1::SkinInfluence;
  std::array<SkinInfluence,4> skin{{{1,0.f},{2,0.f},{3,0.f},{4,0.f}}};
  need(c::character_v1::normalize_skin(skin,{.3333333333,.6666666667,0.,0.}),"normalization");
  need(double(skin[0].weight)+double(skin[1].weight)==1.&&skin[2].weight==0.f&&skin[3].weight==0.f,"partition exact, no new influence");
 }
 // GGX peak for aligned unit directions, analytical reference (no cancellation).
 const c::V3 n{0,1,0};const double rough=.08;
 const double exact=.04/(4*c::pi*rough*rough*rough*rough);
 const double olderr=std::abs(old_ggx(n,n,n,rough)-exact),newerr=std::abs(c::ggx_specular(n,n,n,rough)-exact);
 need(newerr<=olderr&&newerr<1e-12,"GGX aligned peak accuracy");
 double max_rel=0;
 for(unsigned i=1;i<=48;++i)for(unsigned j=1;j<=48;++j)for(double r:{.08,.16,.35,.75,1.}){
  const auto l=c::normal({i/19.,1.,.11}),v=c::normal({-j/19.,1.,-.13});
  const auto a=old_ggx(n,l,v,r),b=c::ggx_specular(n,l,v,r);
  need(std::isfinite(b)&&b>=0,"GGX finite nonnegative");
  max_rel=(std::max)(max_rel,std::abs(a-b)/(std::max)(1e-15,a));
 }
 need(max_rel<1e-11,"GGX bounded change");
 // At an extremely grazing but positive angle, avoid division by a zero product.
 need(std::isfinite(c::ggx_specular(n,{1.,1e-200,0.},{-1.,1e-200,0.},.4)),"grazing GGX finite");
 double faded=0;for(unsigned i=0;i<10000;++i){
  const double duration=.4,t=duration*i/10000.,w=(std::min)(.035,duration*.2);
  const double old=c::smooth(std::clamp(t/w,0.,1.))*c::smooth(std::clamp((duration-t)/w,0.,1.));
  faded=(std::max)(faded,std::abs(c::prompt_v1::fade(t,duration)-old));
 }
 need(faded==0.,"fade exact parity");
 for(unsigned i=0;i<100;++i)for(unsigned j=0;j<100;++j){
  const double u=i/99.,v=j/99.;
  need(c::filtered_noise(u,v,64,64,12,32,32)==.5,"discarded octave is exactly midpoint");
 }
 const auto light=c::normal({-.5,.8,-.5});const auto rays=c::light_rays(light);
 const std::array<c::Sphere,3> scene{{{{-.62,-.1,1.5},.73,{}},{{.74,-.23,2.6},.59,{}},{{.1,.35,3.3},.44,{}}}};
 // Compare the same rays and physical shadow samples for varied positions.
 constexpr unsigned samples=180000;
 const auto position=[](unsigned i){return c::V3{double(i%127)/32.-2.,-.98,double(i%173)/32.};};
 for(unsigned i=0;i<12000;++i)need(old_visibility(position(i),n,light,scene,3)==c::light_visibility(position(i),n,rays,scene,3),"shadow parity");
 auto time=[&](auto f,double& sum){const auto start=std::chrono::steady_clock::now();sum=0.;
  for(unsigned i=0;i<samples;++i)sum+=f(position(i));
  return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();};
 std::array<double,5> before{},after{};double a=0,b=0;
 for(unsigned rep=0;rep<5;++rep){
  auto oldrun=[&](){return time([&](c::V3 p){return old_visibility(p,n,light,scene,3);},a);};
  auto newrun=[&](){return time([&](c::V3 p){return c::light_visibility(p,n,rays,scene,3);},b);};
  if(rep%2==0){before[rep]=oldrun();after[rep]=newrun();}else{after[rep]=newrun();before[rep]=oldrun();}
  need(a==b,"timed shadow exact parity");
 }
 std::sort(before.begin(),before.end());std::sort(after.begin(),after.end());
 std::cout<<std::setprecision(17)<<"{\"specialist_old\":"<<old<<",\"specialist_new\":1,\"ggx_peak_old_abs_error\":"<<olderr<<",\"ggx_peak_new_abs_error\":"<<newerr
 <<",\"ggx_cases\":11520,\"ggx_max_relative_delta\":"<<max_rel<<",\"fade_cases\":10000,\"fade_max_error\":"<<faded
 <<",\"filtered_octave_cases\":10000,\"shadow_parity_cases\":12000,\"shadow_samples_per_run\":"<<samples
 <<",\"shadow_old_median_ms\":"<<before[2]<<",\"shadow_new_median_ms\":"<<after[2]<<",\"guarded\":"<<count.guarded<<",\"exact\":"<<count.exact<<",\"rejected\":"<<count.rejected<<"}\n";
}
