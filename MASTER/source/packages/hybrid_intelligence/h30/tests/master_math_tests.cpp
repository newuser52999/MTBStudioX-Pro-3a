// Test-only reconstruction of the prior owner harmonic expression to measure
// the actual cached production kernel. No new runtime or score duplicated.
#include "mtb_prompt_v1.hpp"
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>
namespace p=mtb::ai::creative::prompt_v1;
namespace math=mtb::ai::creative::h30;
static double prior(double hz,double t,double duration,double brightness,unsigned rate){
 if(!(hz>0)||!(duration>0)||t<0||t>=duration||!std::isfinite(hz+t+duration+brightness))return 0;
 const double phase=2*mtb::ai::creative::pi*hz*t;double v=0,norm=0,amp=1;
 for(unsigned h=1;h<=6&&h*hz<.45*rate;++h){
  v+=amp*std::exp(-.7*(h-1)*t/duration)*std::sin(h*phase);norm+=amp;amp*=std::clamp(brightness,0.,.45);}
 return v/(std::max)(1.,norm);
}
int main(){
 math::Counters count{};math::Scope scope(count);
 double worst=0;
 for(const double hz:{55.,440.,1700.,6200.,12000.})for(const double duration:{.15,.5,2.})for(const double brightness:{0.,.12,.45}){
  const auto plan=p::HarmonicPlan::make(hz,duration,brightness,24000);
  for(unsigned t=0;t<1000;++t){
   const double time=duration*t/1000.;worst=(std::max)(worst,std::abs(plan.sample(time)-prior(hz,time,duration,brightness,24000)));
  }
 }
 if(worst>2e-14||count.rejected||count.guarded==0)throw std::runtime_error("harmonic parity");
 constexpr unsigned N=400000;
 const auto plan=p::HarmonicPlan::make(440.,.5,.32,24000);
 double s1=0,s2=0;
 auto time=[&](auto sample,double& sum){
  const auto start=std::chrono::steady_clock::now();double value=0;
  for(unsigned i=0;i<N;++i)value+=sample((i%12000)/24000.);
  sum=value;
  return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
 };
 std::array<double,5> orig{},cached{};
 for(unsigned i=0;i<5;++i){
  if(i%2==0){orig[i]=time([&](double t){return prior(440.,t,.5,.32,24000);},s1);cached[i]=time([&](double t){return plan.sample(t);},s2);}
  else{cached[i]=time([&](double t){return plan.sample(t);},s2);orig[i]=time([&](double t){return prior(440.,t,.5,.32,24000);},s1);}
 }
 std::sort(orig.begin(),orig.end());std::sort(cached.begin(),cached.end());
 std::cout<<std::setprecision(17)<<"{\"harmonic_cases\":45000,\"max_abs_sample_error\":"<<worst
          <<",\"baseline_median_ms\":"<<orig[2]<<",\"cached_median_ms\":"<<cached[2]<<",\"samples_per_run\":"<<N
          <<",\"sum_error\":"<<std::abs(s1-s2)<<",\"guarded\":"<<count.guarded<<",\"exact\":"<<count.exact<<"}\n";
}
