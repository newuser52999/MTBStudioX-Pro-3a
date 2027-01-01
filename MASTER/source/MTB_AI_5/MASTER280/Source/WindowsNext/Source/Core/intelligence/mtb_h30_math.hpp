#pragma once
// © 2026 MTBSTUDIOX. H3.0 adapter: existing H2.5 router, no new DD engine.
#include "mtbx/hi/mtb_math_router.hpp"
#ifdef MTB_HM_AML_V10
#include "shared/hm25.hpp"
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
namespace mtb::ai::creative::h30 {
namespace h=mtbx::h25;
struct Counters { unsigned long long guarded=0,exact=0,rejected=0; };
inline thread_local Counters* active=nullptr;
struct Scope {
 Counters& out; Counters* previous;
 explicit Scope(Counters& c):out(c),previous(active){active=&out;}
 ~Scope(){active=previous;}
 Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;
};
inline double reduce(h::Operation op,const double* a,std::size_t n,const double* b=nullptr) noexcept{
 // Only the explicit offline MASTER batch may escalate to exact DD.
#ifdef MTB_HM_AML_V10
 const auto r=active?::mtb::hm25::evaluate({op,a,b,n}):h::fast_rt({op,a,b,n});
#else
 const auto r=active?h::route({op,a,b,n},{h::Tier::Guarded,false,true,1e-13}):h::fast_rt({op,a,b,n});
#endif
 if(active){
  if(r.used==h::Tier::ExactDD)++active->exact;else ++active->guarded;
  if(!r.usable())++active->rejected;
 }
 return r.usable()?r.value.hi+r.value.lo:std::numeric_limits<double>::quiet_NaN();
}
inline double sum(const double* a,std::size_t count) noexcept{return reduce(h::Operation::Sum,a,count);}
template<std::size_t N> inline double sum(const std::array<double,N>& a) noexcept{return sum(a.data(),N);}
// Robust scale before norm: no overflow from squaring large finite vectors.
inline std::array<double,3> normal3(const std::array<double,3>& a) noexcept {
 if(!std::all_of(a.begin(),a.end(),[](double v){return std::isfinite(v);}))return {0,1,0};
 const double s=(std::max)({std::abs(a[0]),std::abs(a[1]),std::abs(a[2])});
 if(!(s>0))return {0,1,0};
 const std::array<double,3> scaled{a[0]/s,a[1]/s,a[2]/s};
 const double length=reduce(h::Operation::Norm2,scaled.data(),scaled.size());
 if(!(length>0)||!std::isfinite(length))return {0,1,0};
 const double cutoff=1e-12/length;
 // HM 2.3. A rounded norm can land on either side of the minimum.
 // Resolve the sign of |a|^2 - (1e-12)^2 using the shared exact dot.
 // Only offline calls near the boundary can enter this branch.
 if(active&&std::abs(s-cutoff)<=16*std::numeric_limits<double>::epsilon()*cutoff){
  const std::array<double,4> x{a[0],a[1],a[2],1e-12};
  const std::array<double,4> y{a[0],a[1],a[2],-1e-12};
  if(!(reduce(h::Operation::Dot,x.data(),x.size(),y.data())>0))return {0,1,0};
 }else if(s<=cutoff)return {0,1,0};
 return {scaled[0]/length,scaled[1]/length,scaled[2]/length};
}
// Hot ray path: preserve ordinary binary64 arithmetic; use H2.5 exact
// escalation only for near-cancelling discriminants in explicit offline work.
inline double ray_hit(double b,double c) noexcept{
 // HM2.0: avoid b*b overflow. Solve in units of abs(b), then
 // recover the smaller root by Vieta without materialising 2*abs(b).
 if(std::isfinite(b)&&std::isfinite(c)&&std::abs(b)>=0x1p512){
  const double scale=std::abs(b);
  const double d=std::fma(-c/scale,1./scale,1.);
  if(d<0)return std::numeric_limits<double>::infinity();
  const double farRoot=-std::copysign(1.+std::sqrt(d),b);
  const double nearRoot=(c/scale)/farRoot;
  if(nearRoot>1e-5)return nearRoot;
  return farRoot>0?farRoot*scale:std::numeric_limits<double>::infinity();
 }
 const double bb=b*b;double disc=bb-c;
 if(active&&std::isfinite(bb)&&std::isfinite(c)&&
    std::abs(disc)<=16*std::numeric_limits<double>::epsilon()*((std::max)(std::abs(bb),std::abs(c)))){
  const std::array<double,2> left{b,-c},right{b,1.};
  disc=reduce(h::Operation::Dot,left.data(),left.size(),right.data());
 }else if(active&&std::abs(disc)<0x1p-16*bb){
  // HM 2.3. Avoid rounding b*b before subtracting nearly equal c.
  disc=std::fma(b,b,-c);
 }
 const double inf=std::numeric_limits<double>::infinity();
 if(!(disc>=0)||!std::isfinite(disc))return inf;
 const double root=std::sqrt(disc);
 double t=-b-root,u=-b+root;
 // Vieta recovery for a severely cancelled root. Do not change ordinary rays.
 const double limit=(active?0x1p-8:1e-4)*((std::max)(std::abs(b),root));
 if(std::abs(t)<limit&&u!=0)t=c/u;
 else if(std::abs(u)<limit&&t!=0)u=c/t;
 if(t>u)std::swap(t,u);
 return t>1e-5?t:(u>1e-5?u:inf);
}
}
