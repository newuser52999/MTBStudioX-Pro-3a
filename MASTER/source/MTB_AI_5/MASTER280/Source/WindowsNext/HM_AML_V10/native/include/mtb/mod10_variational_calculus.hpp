// SPDX-License-Identifier: Apache-2.0
// Adapted from supplied Module 10. Recursive symmetric compositions.
#pragma once
#include "mtb/core/scalar_traits.hpp"
#include <stdexcept>
#include <vector>
#include <array>
namespace mtb::math::mod10 {
template<class S> using Vec=std::vector<S>;
template<class S> struct PhaseState{Vec<S> q,p;};
template<class S,std::size_t N> struct FixedPhaseState{std::array<S,N> q,p;};
template<class S,class F,class State> void verlet_impl(State& st,F&& accel,const S& dt){
 auto half=S(0.5)*dt;
 auto kick=[&]{
  auto a=accel(st.q);
  if(a.size()!=st.q.size()||st.p.size()!=a.size())throw std::invalid_argument("state dimension");
  for(size_t i=0;i<a.size();++i)st.p[i]=st.p[i]+half*a[i];
 };
 kick();
 for(size_t i=0;i<st.q.size();++i)st.q[i]=st.q[i]+dt*st.p[i];
 kick();
}
template<class S,class F> void step_verlet(PhaseState<S>& st,F&& accel,const S& dt){verlet_impl<S>(st,accel,dt);}
template<class S,std::size_t N,class F> void step_verlet(FixedPhaseState<S,N>& st,F&& accel,const S& dt){verlet_impl<S>(st,accel,dt);}

template<int N,class S,class F> void compose(PhaseState<S>& st,F& accel,S h){
 if constexpr(N==2)step_verlet(st,accel,h);
 else{
  static const S w=S(1)/(S(2)-core::ScalarTraits<S>::pow(S(2),S(1)/S(N-1)));
  compose<N-2>(st,accel,w*h);
  compose<N-2>(st,accel,(S(1)-S(2)*w)*h);
  compose<N-2>(st,accel,w*h);
 }
}
template<class S,class F> void step_forest_ruth(PhaseState<S>& st,F&& f,const S& h){compose<4>(st,f,h);}
template<class S,class F> void step_yoshida6(PhaseState<S>& st,F&& f,const S& h){compose<6>(st,f,h);}
template<class S,class F> void step_yoshida8(PhaseState<S>& st,F&& f,const S& h){compose<8>(st,f,h);}
template<class S,class F> void step_rk4(PhaseState<S>& st,F&& f,const S& h){
 auto add=[](Vec<S> a,const Vec<S>& b,S t){
  if(a.size()!=b.size())throw std::invalid_argument("state dimension");
  for(size_t i=0;i<a.size();i++)a[i]=a[i]+t*b[i];
  return a;
 };
 S half=S(.5)*h;
 auto a=f(st.q),b=add(st.p,a,half),c=f(add(st.q,st.p,half));
 auto d=add(st.p,c,half),e=f(add(st.q,b,half));
 auto g=add(st.p,e,h),j=f(add(st.q,d,h));
 if(j.size()!=st.q.size())throw std::invalid_argument("state dimension");
 S w=(S(1)/S(6))*h;
 for(size_t i=0;i<j.size();++i){
  st.q[i]=st.q[i]+w*(st.p[i]+S(2)*b[i]+S(2)*d[i]+g[i]);
  st.p[i]=st.p[i]+w*(a[i]+S(2)*c[i]+S(2)*e[i]+j[i]);
 }
}
template<class S>struct ConservationReport{
 PhaseState<S> final_state;
 S energy_initial{},energy_final{},max_rel_energy_drift{},max_angular_momentum_drift{},max_lrl_eccentricity_drift{};
 int steps{};
};
template<class S> ConservationReport<S> verify_kepler_orbit(const S& e,int steps,const S& end,int kind){
 using T=core::ScalarTraits<S>;
 if(steps<=0||kind<0||kind>4||!(e>=S(0)&&e<S(1))||!T::is_finite(end))throw std::invalid_argument("orbit");
 PhaseState<S> st{{S(1)-e,S(0)},{S(0),T::sqrt((S(1)+e)/(S(1)-e))}};
 auto& q=st.q;auto& p=st.p;
 auto accel=[](const Vec<S>& x){
  S r=x[0]*x[0]+x[1]*x[1],k=S(-1)/(r*T::sqrt(r));
  return Vec<S>{k*x[0],k*x[1]};
 };
 auto radius=[&]{return T::sqrt(q[0]*q[0]+q[1]*q[1]);};
 auto H=[&]{return S(.5)*(p[0]*p[0]+p[1]*p[1])-S(1)/radius();};
 auto L=[&]{return q[0]*p[1]-q[1]*p[0];};
 auto ex=[&]{return p[1]*L()-q[0]/radius();};
 auto ey=[&]{return -p[0]*L()-q[1]/radius();};
 S h=end/S(steps),h0=H(),l0=L(),x0=ex(),y0=ey();
 ConservationReport<S> r{};r.steps=steps;r.energy_initial=h0;
 for(int i=0;i<steps;i++){
  switch(kind){
   case 0:step_verlet(st,accel,h);break;
   case 1:step_forest_ruth(st,accel,h);break;
   case 2:step_yoshida6(st,accel,h);break;
   case 3:step_rk4(st,accel,h);break;
   case 4:step_yoshida8(st,accel,h);break;
  }
  S dx=ex()-x0,dy=ey()-y0;
  if(!T::is_finite(H())||!T::is_finite(dx)||!T::is_finite(dy))throw std::domain_error("orbit divergence");
  r.max_rel_energy_drift=std::max(r.max_rel_energy_drift,T::abs((H()-h0)/h0));
  r.max_angular_momentum_drift=std::max(r.max_angular_momentum_drift,T::abs(L()-l0));
  r.max_lrl_eccentricity_drift=std::max(r.max_lrl_eccentricity_drift,T::sqrt(dx*dx+dy*dy));
 }
 r.energy_final=H();r.final_state=st;return r;
}
}
