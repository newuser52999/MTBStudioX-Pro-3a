// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// One persistent bank for the eight existing learned specialist families.
#pragma once
#include "../mtb_shared_pool.hpp"
#include "mtb_weight_store.hpp"
#include "mtb_shape_v3.hpp"
#include "mtb_character_v1.hpp"
#include "mtb_prompt_v1.hpp"
#include <cstring>
#include <type_traits>

namespace mtb::ai::creative::specialists {
struct Bank {
 std::remove_const_t<decltype(shape_v3::scales)> shape_s=shape_v3::scales;
 std::remove_const_t<decltype(shape_v3::coefficients)> shape_q=shape_v3::coefficients;
 std::remove_const_t<decltype(character_v1::scales)> character_s=character_v1::scales;
 std::remove_const_t<decltype(character_v1::coefficients)> character_q=character_v1::coefficients;
 std::remove_const_t<decltype(prompt_v1::scales)> prompt_s=prompt_v1::scales;
 std::remove_const_t<decltype(prompt_v1::coefficients)> prompt_q=prompt_v1::coefficients;
};
inline constexpr auto payload_bytes=shape_v3::payload_bytes+character_v1::payload_bytes+prompt_v1::payload_bytes;
static_assert(payload_bytes==12016,"all eight specialists' numeric payload");
struct Metric {double max=0,rms=0;};
inline double polynomial(const std::array<std::int32_t,terms>& q,double scale,const std::array<double,terms>& x){
 double y=0;for(unsigned k=0;k<terms;++k)y+=q[k]*x[k];return y*scale;
}
inline double target(unsigned head,const Input& x){
 return head<6?character_v1::reference(x)[head]:prompt_v1::reference(static_cast<prompt_v1::Family>((head-6)/3),x)[(head-6)%3];
}
inline Metric metric(unsigned head,const std::array<std::int32_t,terms>& q,double scale){
 Metric m;unsigned n=0;
 const auto check=[&](const Input& x){auto e=std::abs(polynomial(q,scale,basis(x))-target(head,x));
  if(!std::isfinite(e))e=1e100;m.max=(std::max)(m.max,e);m.rms+=e*e;++n;};
 for(unsigned i=0;i<=8;++i)for(unsigned j=0;j<=8;++j)for(unsigned k=0;k<=8;++k)check({i/8.,j/8.,k/8.});
 std::uint64_t seed=0x98f5d03817a20b7full+head;
 for(unsigned i=0;i<512;++i)check({random01(seed),random01(seed),random01(seed)});
 m.rms=std::sqrt(m.rms/n);return m;
}
inline bool dominates(const Metric& next,const Metric& prev){
 return std::isfinite(next.rms)&&next.max<=prev.max+1e-15&&next.rms<=prev.rms+1e-15;
}
// Automatic promotion only. Keep explicit V2 imports backward compatible.
inline bool useful_gain(Metric next,Metric old){
 constexpr double relative=1e-6;
 if(!std::isfinite(next.max)||!std::isfinite(next.rms)||
    next.max>old.max||next.rms>old.rms)return false;
 return old.max-next.max>relative*old.max || old.rms-next.rms>relative*old.rms;
}
inline double gaussian(std::uint64_t& seed){
 return std::sqrt(-2*std::log((std::max)(1e-12,random01(seed))))*std::cos(2*pi*random01(seed));
}
inline void observation(std::uint64_t& seed,shape_v3::Profile& p,shape_v3::Coeff& truth){
 for(unsigned i=0;i<4;++i)truth[i]=mix(shape_v3::lower[i],shape_v3::upper[i],random01(seed));
 const double size=64u<<(step(seed)%3);const auto bias=.005*gaussian(seed);
 for(unsigned i=0;i<16;++i){const auto t=shape_v3::ordinate(i);
  auto z=shape_v3::product(shape_v3::basis(t),truth)+.009*gaussian(seed)+(random01(seed)-.5)*2/size+bias*std::sqrt(1-t*t);
  if(random01(seed)<.075)z+=.018*gaussian(seed);p[i]=(std::max)(.01,z);
 }
}
inline Metric shape_metric(const Bank& b,std::uint64_t seed=0xd79a751b241f7f11ull,unsigned n=1024){
 Metric m;
 for(unsigned j=0;j<n;++j){shape_v3::Profile p;shape_v3::Coeff truth;observation(seed,p,truth);
  const auto v=shape_v3::student_fit(p,b.shape_s,b.shape_q);
  for(unsigned i=0;i<16;++i){const auto f=shape_v3::basis(shape_v3::ordinate(i));
   const auto e=std::abs(shape_v3::product(f,v)-shape_v3::product(f,truth));
   if(!std::isfinite(e))return {1e100,1e100};m.max=(std::max)(m.max,e);m.rms+=e*e;}
 }m.rms=std::sqrt(m.rms/(16*n));return m;
}
inline bool admissible(const Bank& before,const Bank& next){
 const auto prior=shape_metric(before),future=shape_metric(next);
 if(future.rms>.012||!dominates(future,prior))return false;
 for(unsigned h=0;h<24;++h){
  const auto& q=h<6?next.character_q[h]:next.prompt_q[h-6];const auto s=h<6?next.character_s[h]:next.prompt_s[h-6];
  const auto& a=h<6?before.character_q[h]:before.prompt_q[h-6];const auto t=h<6?before.character_s[h]:before.prompt_s[h-6];
  auto now=metric(h,q,s);if(now.max>.001||!dominates(now,metric(h,a,t)))return false;
 }return true;
}
template<std::size_t N>
inline bool quantize(const std::array<double,N>& w,std::array<std::int32_t,N>& q,double& scale){
 double peak=0;for(auto z:w){if(!std::isfinite(z))return false;peak=(std::max)(peak,std::abs(z));}
 scale=(std::max)(1e-16,peak/2147483000.);if(scale>.001)return false;
 for(unsigned i=0;i<N;++i)q[i]=static_cast<std::int32_t>(std::llround(w[i]/scale));return true;
}
inline void refit_polynomial(Bank& b){
 // Discrete cosine quadrature on Chebyshev nodes. Higher-order models use
 // the shared basis; coefficients selected only on independent validation.
 constexpr unsigned nodes=12;
 std::array<std::array<double,terms>,24> sum{};
 for(unsigned i=0;i<nodes;++i)for(unsigned j=0;j<nodes;++j)for(unsigned k=0;k<nodes;++k){
  const Input x{.5*(1+std::cos(pi*(i+.5)/nodes)),.5*(1+std::cos(pi*(j+.5)/nodes)),.5*(1+std::cos(pi*(k+.5)/nodes))};
  const auto f=basis(x);for(unsigned h=0;h<24;++h){const auto z=target(h,x);for(unsigned t=0;t<terms;++t)sum[h][t]+=z*f[t];}
 }
 for(unsigned h=0;h<24;++h){for(unsigned t=0;t<terms;++t){const auto p=powers[t];sum[h][t]*=double(1u<<((p.a!=0)+(p.b!=0)+(p.c!=0)))/(nodes*nodes*nodes);}
  std::array<std::int32_t,terms> q{};double s=0;
  auto& a=h<6?b.character_q[h]:b.prompt_q[h-6];auto& t=h<6?b.character_s[h]:b.prompt_s[h-6];
  if(quantize(sum[h],q,s)&&dominates(metric(h,q,s),metric(h,a,t))){a=q;t=s;}
 }
}
inline void refit_shape(Bank& b){
 // Ridge fit on fresh original noisy analytic silhouettes. Pivoted elimination
 // for the 17x17 SPD system; all four targets share its factorization.
 double a[17][21]{};std::uint64_t seed=0x3f71307d8817ee89ull;
 for(unsigned i=0;i<16384;++i){shape_v3::Profile p;shape_v3::Coeff truth;observation(seed,p,truth);
  std::array<double,17> x{};x[0]=1;std::copy(p.begin(),p.end(),x.begin()+1);
  for(unsigned j=0;j<17;++j){for(unsigned k=0;k<17;++k)a[j][k]+=x[j]*x[k];for(unsigned k=0;k<4;++k)a[j][17+k]+=x[j]*truth[k];}
 }
 for(unsigned j=1;j<17;++j)a[j][j]+=.005;
 for(unsigned j=0;j<17;++j){unsigned k=j;for(unsigned i=j+1;i<17;++i)if(std::abs(a[i][j])>std::abs(a[k][j]))k=i;
  for(unsigned i=j;i<21;++i)std::swap(a[j][i],a[k][i]);const auto d=a[j][j];if(!std::isfinite(d)||std::abs(d)<1e-12)return;
  for(unsigned i=j;i<21;++i)a[j][i]/=d;
  for(unsigned i=0;i<17;++i)if(i!=j){const auto q=a[i][j];for(unsigned l=j;l<21;++l)a[i][l]-=q*a[j][l];}
 }
 auto candidate=b;for(unsigned k=0;k<4;++k){std::array<double,17> w{};for(unsigned j=0;j<17;++j)w[j]=a[j][17+k];
  if(!quantize(w,candidate.shape_q[k],candidate.shape_s[k]))return;
 }if(dominates(shape_metric(candidate),shape_metric(b)))b=candidate;
}

// Extra independent holdout for refits. The serialized V2 format and existing
// import gate remain unchanged, so a previous valid checkpoint can still load.
inline Metric independent_metric(unsigned head,const std::array<std::int32_t,terms>& q,double scale, bool stress=false){
 Metric m;std::uint64_t seed=stress?0xa13cc7e2816917dfull:0x152926e54d6756b1ull+head;
 const unsigned count=stress?16384u:2048u;
 for(unsigned i=0;i<count;++i){Input x{random01(seed),random01(seed),random01(seed)};
  const auto e=std::abs(polynomial(q,scale,basis(x))-target(head,x));m.max=(std::max)(m.max,e);m.rms+=e*e;}
 m.rms=std::sqrt(m.rms/count);return m;
}
// Separate boundary-heavy acceptance probes for quantized line search.
inline Metric boundary_metric(unsigned head,const std::array<std::int32_t,terms>& q,double scale){
 Metric m;std::uint64_t seed=0x626f756e64617279ull+head;
 for(unsigned i=0;i<768;++i){
  Input x{random01(seed),random01(seed),random01(seed)};x[i%3]=(i/3)%2?1.:0.;
  const double e=std::abs(polynomial(q,scale,basis(x))-target(head,x));
  m.max=(std::max)(m.max,e);m.rms+=e*e;
 }m.rms=std::sqrt(m.rms/768);return m;
}
inline double radical_inverse(unsigned i,unsigned base){
 double f=1.,x=0;while(i){f/=base;x+=f*(i%base);i/=base;}return x;
}
// Centered Latin hypercube. Shuffle each marginal separately with a fixed seed.
inline mtb::memory::CreativeBuffer<Input> stratified_controls(){
 constexpr unsigned n=2048;
 mtb::memory::CreativeBuffer<Input> rows(n);
 std::uint64_t seed=0x4c48533820261226ull;
 for(unsigned axis=0;axis<3;++axis){
  for(unsigned i=0;i<n;++i)rows[i][axis]=(i+.5)/n;
  for(unsigned i=n;i>1;--i)std::swap(rows[i-1][axis],rows[step(seed)%i][axis]);
 }
 return rows;
}
inline void refine_polynomial(Bank& b,bool backtrack=false,bool face_training=false,bool quasi=false,bool hammersley=false,bool stratified=false){
 // Lawson-inspired weighted coordinate projections on a separate Chebyshev
 // tensor grid. Quantize candidates after each sweep; retain only models that
 // dominate BOTH the original gate and a fresh fixed independent holdout.
 const unsigned nodes=face_training?9:backtrack?13:11;
 mtb::memory::CreativeBuffer<Input> data;mtb::memory::CreativeBuffer<std::array<double,terms>> features;
 data.reserve(nodes*nodes*nodes);features.reserve(nodes*nodes*nodes);
 if(stratified){data=stratified_controls();for(const auto& x:data)features.push_back(basis(x));}
 else if(hammersley){for(unsigned i=0;i<2048;++i){const Input x{(i+.5)/2048.,radical_inverse(i,2),radical_inverse(i,3)};data.push_back(x);features.push_back(basis(x));}}
 else if(quasi){for(unsigned i=1;i<=1536;++i){const Input x{radical_inverse(i,2),radical_inverse(i,3),radical_inverse(i,5)};data.push_back(x);features.push_back(basis(x));}}
 else for(unsigned i=0;i<nodes;++i)for(unsigned j=0;j<nodes;++j)for(unsigned k=0;k<nodes;++k){
  const Input x{.5*(1+std::cos(pi*(i+.5)/nodes)),.5*(1+std::cos(pi*(j+.5)/nodes)),.5*(1+std::cos(pi*(k+.5)/nodes))};
  data.push_back(x);features.push_back(basis(x));}
 const auto interior=data.size();
 if(face_training)for(unsigned axis=0;axis<3;++axis)for(unsigned side=0;side<2;++side)for(unsigned i=0;i<nodes;++i)for(unsigned j=0;j<nodes;++j){
  Input x{};x[axis]=side;x[(axis+1)%3]=(i+.5)/nodes;x[(axis+2)%3]=(j+.5)/nodes;data.push_back(x);features.push_back(basis(x));}
 mtb::memory::CreativeBuffer<double> residual(data.size()),weight(data.size());
 for(unsigned h=0;h<24;++h){
  auto& q=h<6?b.character_q[h]:b.prompt_q[h-6];auto& scale=h<6?b.character_s[h]:b.prompt_s[h-6];
  auto gate=metric(h,q,scale),hold=independent_metric(h,q,scale),edge=boundary_metric(h,q,scale);
  std::array<double,terms> w{};for(unsigned j=0;j<terms;++j)w[j]=q[j]*scale;
  for(unsigned i=0;i<data.size();++i)residual[i]=target(h,data[i])-polynomial(q,scale,features[i]);
  for(unsigned sweep=0;sweep<(face_training?2u:backtrack?3u:5u);++sweep){
   double maxerr=1e-15;for(auto e:residual)maxerr=(std::max)(maxerr,std::abs(e));
   for(unsigned i=0;i<data.size();++i){const double x=std::abs(residual[i])/maxerr;weight[i]=(1+double(sweep)*x*x)*(face_training&&i>=interior?2.:1.);}
   for(unsigned j=0;j<terms;++j){double numerator=0,denominator=0;
    for(unsigned i=0;i<data.size();++i){const auto f=features[i][j];numerator+=weight[i]*f*residual[i];denominator+=weight[i]*f*f;}
    if(denominator<=1e-12)continue;const auto delta=numerator/denominator;w[j]+=delta;
    for(unsigned i=0;i<data.size();++i)residual[i]-=delta*features[i][j];
   }
   // Quantization-aware damped projection: a full real-valued step may
   // regress one gate after rounding; search a bounded segment instead.
   const auto original=q;const double original_scale=scale;
   for(double t:{1.,.5,.25,.125}){
    if(!backtrack&&t!=1.)break;
    std::array<double,terms> blend{};for(unsigned j=0;j<terms;++j)blend[j]=mix(original[j]*original_scale,w[j],t);
    std::array<std::int32_t,terms> trial{};double z=0;if(!quantize(blend,trial,z))continue;
    const auto g=metric(h,trial,z),test=independent_metric(h,trial,z);
    if(!dominates(g,gate)||!dominates(test,hold))continue;
    const auto e=boundary_metric(h,trial,z);if(backtrack&&!dominates(e,edge))continue;
    if(stratified && !dominates(independent_metric(h,trial,z,true),
                                independent_metric(h,q,scale,true)))continue;
    q=trial;scale=z;gate=g;hold=test;edge=e;break;
   }
  }
 }
}
inline void refine_shape(Bank& b,bool blend=false,bool extra=false,bool new_samples=false,bool extra_stream=false,bool fresh=false){
 // Fresh 65,536 synthetic observations. Fit shared sufficient statistics,
 // test several shrinkage strengths; independent truth check prevents a
 // favorable fit to the original validation seed alone.
 double sufficient[17][21]{};std::uint64_t seed=fresh?0x4c48535348415045ull:extra_stream?0x6d7462706f6c6973ull:new_samples?0x6d7462726566696eull:extra?0x6d746265766f6c76ull:blend?0x6d74627368617065ull:0xa57f4a19b7303d12ull;
 for(unsigned i=0;i<(fresh?12288u:extra_stream?8192u:new_samples?16384u:extra?24576u:blend?32768u:65536u);++i){shape_v3::Profile p;shape_v3::Coeff truth;observation(seed,p,truth);
  std::array<double,17> x{};x[0]=1;std::copy(p.begin(),p.end(),x.begin()+1);
  for(unsigned j=0;j<17;++j){for(unsigned k=0;k<17;++k)sufficient[j][k]+=x[j]*x[k];for(unsigned k=0;k<4;++k)sufficient[j][17+k]+=x[j]*truth[k];}
 }
 auto gate=shape_metric(b),hold=shape_metric(b,0xe7027113d9164845ull,4096);
 for(double ridge:{.001,.005,.02,.08}){
  double a[17][21];std::memcpy(a,sufficient,sizeof(a));for(unsigned j=1;j<17;++j)a[j][j]+=ridge;
  bool valid_fit=true;for(unsigned j=0;j<17;++j){unsigned k=j;for(unsigned i=j+1;i<17;++i)if(std::abs(a[i][j])>std::abs(a[k][j]))k=i;
   for(unsigned i=j;i<21;++i)std::swap(a[j][i],a[k][i]);const auto d=a[j][j];if(!std::isfinite(d)||std::abs(d)<1e-12){valid_fit=false;break;}
   for(unsigned i=j;i<21;++i)a[j][i]/=d;for(unsigned i=0;i<17;++i)if(i!=j){const auto q=a[i][j];for(unsigned l=j;l<21;++l)a[i][l]-=q*a[j][l];}
  }if(!valid_fit)continue;
  auto candidate=b;for(unsigned k=0;k<4;++k){std::array<double,17> w{};for(unsigned j=0;j<17;++j)w[j]=a[j][17+k];if(!quantize(w,candidate.shape_q[k],candidate.shape_s[k])){valid_fit=false;break;}}
  if(!valid_fit)continue;
  const auto original=b;
  for(double t:{1.,.5,.25,.125}){
   if(!blend&&t!=1.)break;auto trial=candidate;
   if(t!=1.)for(unsigned k=0;k<4;++k){std::array<double,17> w{};
    for(unsigned j=0;j<17;++j)w[j]=mix(original.shape_q[k][j]*original.shape_s[k],candidate.shape_q[k][j]*candidate.shape_s[k],t);
    if(!quantize(w,trial.shape_q[k],trial.shape_s[k])){valid_fit=false;break;}}
   if(!valid_fit)break;const auto g=shape_metric(trial),test=shape_metric(trial,0xe7027113d9164845ull,4096);
   if(dominates(g,gate)&&dominates(test,hold)){b=trial;gate=g;hold=test;break;}
  }
 }
}

class Runtime {
 struct State {weights::Store store;std::mutex mutex;Bank bank;};
 std::shared_ptr<State> state_=mtb::memory::creative_model<State>();
 friend class ::mtb::ai::weights::Store;
public:
 using Checkpoint=weights::Bytes;
 static_assert(sizeof(double)==8&&std::numeric_limits<double>::is_iec559,"checkpoint requires binary64");
 static constexpr std::size_t checkpoint_bytes=payload_bytes+16;
 bool bind_weights(const std::filesystem::path& root){return state_->store.bind(*this,root,"specialists-v2.bin");}
 std::string status()const{return state_->store.status();}
 Bank snapshot()const{std::lock_guard<std::mutex> lock(state_->mutex);return state_->bank;}
 Checkpoint export_checkpoint()const{
  auto b=snapshot();Checkpoint out{'M','T','B','S','P','C',2,0};out.reserve(checkpoint_bytes);
  auto put=[&](std::uint64_t x,unsigned n){for(unsigned i=0;i<n;++i)out.push_back(std::uint8_t(x>>(8*i)));};
  auto pack=[&](const auto& s,const auto& q){for(unsigned k=0;k<s.size();++k){std::uint64_t v;std::memcpy(&v,&s[k],8);put(v,8);for(auto z:q[k])put(static_cast<std::uint32_t>(z),4);}};
  pack(b.shape_s,b.shape_q);pack(b.character_s,b.character_q);pack(b.prompt_s,b.prompt_q);
  put(generators::Runtime::checksum(out,out.size()),8);return out;
 }
 bool import_checkpoint(const Checkpoint& data,bool consent){
  if(!consent||data.size()!=checkpoint_bytes)return false;
  return state_->store.update(*this,[&](Runtime& trial){return trial.import_memory(data,true);});
 }
 bool retrain(bool consent){
  if(!consent)return false;
  return state_->store.update(*this,[](Runtime& trial){
   const auto current=trial.snapshot();Bank b;
   // First-run embedded fallback can benefit from the previous refit, then
   // the new two-holdout refinement. Do not regress the fresh holdout either.
   auto prior=b;refit_shape(b);refit_polynomial(b);
   if(!dominates(shape_metric(b,0xe7027113d9164845ull,4096),shape_metric(prior,0xe7027113d9164845ull,4096))){b.shape_q=prior.shape_q;b.shape_s=prior.shape_s;}
   for(unsigned h=0;h<24;++h){auto& q=h<6?b.character_q[h]:b.prompt_q[h-6];auto& scale=h<6?b.character_s[h]:b.prompt_s[h-6];
    const auto& old=h<6?prior.character_q[h]:prior.prompt_q[h-6];const auto os=h<6?prior.character_s[h]:prior.prompt_s[h-6];
    if(!dominates(independent_metric(h,q,scale),independent_metric(h,old,os))){q=old;scale=os;}
   }refine_shape(b);refine_polynomial(b);refine_shape(b,true);refine_polynomial(b,true);refine_shape(b,true,true);refine_polynomial(b,true,true);refine_shape(b,true,true,true);refine_polynomial(b,true,false,true);refine_shape(b,true,true,true,true);refine_polynomial(b,true,false,true,true);
   refine_shape(b,true,true,true,true,true);refine_polynomial(b,true,false,false,false,true);
   // Deterministic training from the embedded baseline, followed by
   // non-regression selection against the currently loaded bank.
   if(!useful_gain(shape_metric(b),shape_metric(current))||
      !dominates(shape_metric(b,0xe7027113d9164845ull,4096),shape_metric(current,0xe7027113d9164845ull,4096))){
    b.shape_q=current.shape_q;b.shape_s=current.shape_s;
   }
   for(unsigned h=0;h<24;++h){auto& q=h<6?b.character_q[h]:b.prompt_q[h-6];auto& scale=h<6?b.character_s[h]:b.prompt_s[h-6];
    const auto& old=h<6?current.character_q[h]:current.prompt_q[h-6];const auto os=h<6?current.character_s[h]:current.prompt_s[h-6];
    if(q==old && scale==os)continue;
    if(!useful_gain(independent_metric(h,q,scale,true),independent_metric(h,old,os,true))||
       !dominates(metric(h,q,scale),metric(h,old,os))||!dominates(independent_metric(h,q,scale),independent_metric(h,old,os))||!dominates(boundary_metric(h,q,scale),boundary_metric(h,old,os))){q=old;scale=os;}
   }
   std::lock_guard<std::mutex> lock(trial.state_->mutex);
   if(!admissible(trial.state_->bank,b))return false;trial.state_->bank=b;return true;
  });
 }
private:
 bool import_memory(const Checkpoint& in,bool consent){
  constexpr std::array<std::uint8_t,8> magic{'M','T','B','S','P','C',2,0};
  if(!consent||in.size()!=checkpoint_bytes||!std::equal(magic.begin(),magic.end(),in.begin()))return false;
  if(in==export_checkpoint())return true;
  unsigned pos=8;auto get=[&](unsigned n){std::uint64_t x=0;for(unsigned i=0;i<n;++i)x|=std::uint64_t(in[pos++])<<(8*i);return x;};
  Bank b;auto unpack=[&](auto& s,auto& q){for(unsigned k=0;k<s.size();++k){auto bits=get(8);std::memcpy(&s[k],&bits,8);if(!std::isfinite(s[k])||s[k]<=0||s[k]>.001)return false;
   for(auto& z:q[k]){auto u=get(4);if(u==0x80000000ull)return false;z=static_cast<std::int32_t>(u>=0x80000000ull?static_cast<std::int64_t>(u)-4294967296ll:static_cast<std::int64_t>(u));}}return true;};
  if(!unpack(b.shape_s,b.shape_q)||!unpack(b.character_s,b.character_q)||!unpack(b.prompt_s,b.prompt_q)||
   get(8)!=generators::Runtime::checksum(in,in.size()-8))return false;
  std::lock_guard<std::mutex> lock(state_->mutex);
  if(!admissible(state_->bank,b))return false;state_->bank=b;return true;
 }
};
} // namespace mtb::ai::creative::specialists
