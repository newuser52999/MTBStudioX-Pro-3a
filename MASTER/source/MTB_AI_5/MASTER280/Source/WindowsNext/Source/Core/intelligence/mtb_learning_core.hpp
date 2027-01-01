// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Compact numerical student models. No external model or networking at runtime.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace mtb::ai::learning_core {
enum class Module : std::uint8_t {
 ImageGeneration, ImageEditing, Modeling3D, VideoGeneration, ImageUpscaling,
 VideoUpscaling, Animation, Materials, Audio, ReferenceAnalysis, WebDevelopment,
 Reasoning, Count
};
inline constexpr std::size_t modules=12, degree=7, terms=120, grid=8;
inline constexpr double pi=3.141592653589793238462643383279502884;
using Input=std::array<double,3>;
inline constexpr std::array<std::string_view,modules> names{{
 "image-generation","image-editing","3d-modeling","video-generation","image-upscaling",
 "video-upscaling","animation","materials","audio","clone-analysis","web-development","reasoning"}};
inline constexpr std::array<std::string_view,modules> operations{{
 "radial-splat-opacity","linear-alpha-composite","sphere-squared-field",
 "smooth-frame-blend","contrast-aware-interpolation","temporal-confidence-blend",
 "damped-animation-blend","roughness-adjusted-schlick","regularized-audio-gain",
 "reference-feature-similarity","fluid-layout-width","independent-evidence-conjunction"}};
inline bool valid(Module m,const Input& x){
 if(static_cast<std::size_t>(m)>=modules)return false;
 for(double t:x)if(!std::isfinite(t)||t<0||t>1)return false;
 return true;
}
// Explicit numerical reference teacher (NOT an LLM). All inputs normalized;
// source assets, prompts and network requests never enter this interface.
inline double reference(Module m,const Input& v){
 if(!valid(m,v))return std::numeric_limits<double>::quiet_NaN();
 const double x=v[0],y=v[1],z=v[2],d=y-x;
 switch(m){
 case Module::ImageGeneration:return z*std::exp(-3*(x*x+y*y));
 case Module::ImageEditing:return x+d*z;
 case Module::Modeling3D:return 4*((x-.5)*(x-.5)+(y-.5)*(y-.5)+(z-.5)*(z-.5))-.25;
 case Module::VideoGeneration:return x+d*z*z*(3-2*z);
 case Module::ImageUpscaling:return x+d*(z+.5*(2*z-1)*z*(1-z)*d*d);
 case Module::VideoUpscaling:return x+d*z*std::exp(-3*d*d);
 case Module::Animation:return x+d*(1-(1+4*z)*std::exp(-4*z));
 case Module::Materials:{const double r=1-y;return x+(1-x)*r*r*r*r*r*(1-.5*z);}
 case Module::Audio:return (1-z)+z*x/(x+y+.5);
 case Module::ReferenceAnalysis:return std::exp(-2*(x*x+y*y+z*z));
 case Module::WebDevelopment:return x+(1-x)*y*z;
 case Module::Reasoning:return x*y*z;
 default:return std::numeric_limits<double>::quiet_NaN();
 }
}
struct Power{unsigned a,b,c;};
inline constexpr auto powers=[](){
 std::array<Power,terms> p{};std::size_t t=0;
 for(unsigned n=0;n<=degree;++n)for(unsigned a=0;a<=n;++a)
  for(unsigned b=0;b<=n-a;++b)p[t++]={a,b,n-a-b};
 return p;
}();
inline std::array<double,terms> basis(const Input& x){
 std::array<std::array<double,degree+1>,3> axis{};
 for(unsigned k=0;k<3;++k){const double t=2*x[k]-1;axis[k][0]=1;axis[k][1]=t;
  for(unsigned i=2;i<=degree;++i)axis[k][i]=2*t*axis[k][i-1]-axis[k][i-2];}
 std::array<double,terms> out{};
 for(std::size_t i=0;i<terms;++i){const auto p=powers[i];out[i]=axis[0][p.a]*axis[1][p.b]*axis[2][p.c];}
 return out;
}
struct Weights{
 std::array<std::int16_t,terms> coefficients{};
 double scale=0;
};
using Bank=std::array<Weights,modules>;
inline double predict(const Weights& w,const Input& x){
 const auto f=basis(x);double sum=0;
 for(std::size_t i=0;i<terms;++i)sum+=static_cast<double>(w.coefficients[i])*f[i];
 return sum*w.scale;
}
inline std::array<double,terms> fit_reference(Module m){
 std::array<double,terms> w{};
 // Orthogonal tensor Chebyshev projection at Gauss nodes (512 examples).
 for(unsigned a=0;a<grid;++a)for(unsigned b=0;b<grid;++b)for(unsigned c=0;c<grid;++c){
  Input x{(1+std::cos(pi*(a+.5)/grid))*.5,(1+std::cos(pi*(b+.5)/grid))*.5,(1+std::cos(pi*(c+.5)/grid))*.5};
  const auto f=basis(x);const double target=reference(m,x);
  for(std::size_t j=0;j<terms;++j)w[j]+=target*f[j];
 }
 for(std::size_t j=0;j<terms;++j){
  const auto p=powers[j];const unsigned nonzero=(p.a!=0)+(p.b!=0)+(p.c!=0);
  w[j]*=static_cast<double>(1u<<nonzero)/(grid*grid*grid);
 }
 return w;
}
inline Weights quantize(const std::array<double,terms>& w){
 Weights q;double peak=0;
 for(double v:w)peak=(std::max)(peak,std::abs(v));
 q.scale=peak==0?1:peak/32767;
 for(std::size_t i=0;i<terms;++i)q.coefficients[i]=static_cast<std::int16_t>(std::lround(w[i]/q.scale));
 return q;
}
struct Lesson{Module module{};Input input{};double target=0;};
// Only verified numeric labels, not instructions or executable code. Caller must
// have permission to use teacher outputs and explicitly authorize the import.
inline bool verified(const Lesson& l){
 return valid(l.module,l.input)&&std::isfinite(l.target)&&std::abs(l.target-reference(l.module,l.input))<=1e-10;
}
inline bool same_lesson(const Lesson& a,const Lesson& b){return a.module==b.module&&a.input==b.input;}
inline constexpr std::size_t max_lessons=256;
struct Metrics{double max_error=0,rmse=0,baseline_rmse=0;std::size_t tested=0;};
inline Metrics validate(Module m,const Weights& w){
 Metrics v;double squared=0,base=0;
 // Distinct held-out grid including boundaries (729 points), never used for projection.
 for(unsigned a=0;a<=8;++a)for(unsigned b=0;b<=8;++b)for(unsigned c=0;c<=8;++c){
  const Input x{a/8.0,b/8.0,c/8.0};const double y=reference(m,x);
  const double e=std::abs(predict(w,x)-y);
  v.max_error=(std::max)(v.max_error,e);squared+=e*e;
  const double z=y-reference(m,{.5,.5,.5});base+=z*z;++v.tested;
 }
 v.rmse=std::sqrt(squared/v.tested);v.baseline_rmse=std::sqrt(base/v.tested);return v;
}
inline constexpr double maximum_heldout_error=.015;
// Validation is empirical, not a universal certificate. A strict query also
// checks against the reference itself and falls back if its tolerance is exceeded.
inline bool acceptable(const Metrics& m){
 return m.tested==729&&std::isfinite(m.max_error)&&m.max_error<=maximum_heldout_error&&m.rmse<m.baseline_rmse;
}
struct TrainingReport{bool installed=false;std::size_t lessons=0,rejected=0,duplicates=0;std::array<Metrics,modules> metrics{};};
// Pure offline fitting primitive. Verified optional teacher lessons update
// coefficients with bounded normalized least-mean-square residual steps.
inline TrainingReport fit(Bank& out,const std::vector<Lesson>& lessons={}){
 TrainingReport r;if(lessons.size()>max_lessons){r.rejected=lessons.size();return r;}
 std::vector<Lesson> accepted;accepted.reserve(lessons.size());
 for(const auto& l:lessons){
  if(!verified(l)){++r.rejected;continue;}
  if(std::any_of(accepted.begin(),accepted.end(),[&](const Lesson& a){return same_lesson(a,l);}))
   {++r.duplicates;continue;}
  // Reject held-out grid inputs; they may not enter model training.
  if(std::all_of(l.input.begin(),l.input.end(),[](double n){return std::floor(8*n)==8*n;}))
   {++r.rejected;continue;}
  accepted.push_back(l);
 }
 r.lessons=accepted.size();Bank candidate{};
 for(std::size_t k=0;k<modules;++k){
  const auto m=static_cast<Module>(k);auto w=fit_reference(m);
  for(const auto& l:accepted)if(l.module==m){
   auto f=basis(l.input);double y=0,norm=0;
   for(std::size_t j=0;j<terms;++j){y+=w[j]*f[j];norm+=f[j]*f[j];}
   const double step=.125*(l.target-y)/(norm+1);
   for(std::size_t j=0;j<terms;++j)w[j]+=step*f[j];
  }
  candidate[k]=quantize(w);r.metrics[k]=validate(m,candidate[k]);
 }
 if(std::all_of(r.metrics.begin(),r.metrics.end(),acceptable)){out=candidate;r.installed=true;}
 return r;
}
struct Result{bool ok=false,used_student=false;double value=0,observed_error=0;};
inline constexpr double strict_tolerance=1e-13;
inline Result evaluate(const Bank& model,Module m,const Input& x,bool approximate=false,double tolerance=strict_tolerance){
 if(!valid(m,x)||!std::isfinite(tolerance)||tolerance<0||tolerance>maximum_heldout_error)return {};
 const double exact=reference(m,x),learned=predict(model[static_cast<std::size_t>(m)],x);
 const double error=std::abs(exact-learned);
 // Even explicitly approximate requests must pass the independent per-input check.
 const double allowed=approximate?tolerance:(std::min)(tolerance,strict_tolerance);
 if(std::isfinite(error)&&error<=allowed)return {true,true,learned,error};
 return {true,false,exact,std::isfinite(error)?error:0};
}
} // namespace mtb::ai::learning_core
