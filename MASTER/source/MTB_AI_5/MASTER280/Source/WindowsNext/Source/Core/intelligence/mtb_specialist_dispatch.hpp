// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#pragma once
#include "../mtb_engine_memory_service.hpp"
#include "mtb_h30_math.hpp"
#include "../../../HM_AML_V10/hiplive/abi.hpp"
#include <cmath>
#include <atomic>
#include <array>
#include <string_view>
#include <tuple>
#include <algorithm>

namespace mtb::ai::creative::dispatch {
using Backend=bool (*)(const MtbSpecialistInput&,MtbSpecialistOutput&);
inline std::atomic<Backend> backend{nullptr};
inline std::atomic<unsigned long long> completed{0},fallbacks{0};

inline bool launch(MtbHipSpecialist fn,int wave,const MtbSpecialistInput& in,
                   MtbSpecialistOutput& out,bool require890m) {
 if(!fn||(wave!=32&&wave!=64)||!in.rows||in.rows>6||(in.terms!=17&&in.terms!=120))return false;
 auto& service=memory::engine_memory();
 const auto t=service.telemetry().coordinator;
 if(!t.budget.live_gpu_budget||t.ledger.pressure_level==memory::PressureLevel::Critical)return false;
 const auto floor=t.ledger.pressure_level==memory::PressureLevel::Elevated?6:4;
 if(memory::saturating_sub_u64(t.budget.effective_app_budget_bytes,t.ledger.total_allocated_bytes)
     <floor*memory::kBytesPerGiB+65536)return false;
 // One transient device allocation. Keep it charged through synchronous close.
 static_assert(sizeof(MtbSpecialistBatch)<=65536);
 memory::MemoryRequest q;
 q.domain=memory::UmaDomain::GpuRender;q.subsystem=memory::Subsystem::AiWorkspace;
 q.bytes=65536;q.tag="gfx1150 specialist rows";
 auto lease=service.allocate(q,[]{return std::make_shared<char>();});
 if(!lease.lease)return false;
 MtbHipReport report{};
 if(fn(&in,&out,&report)||report.width!=wave)return false;
 report.device[255]=0;
 if(require890m&&std::string_view(report.device).find("890M")==std::string_view::npos)return false;
 for(unsigned i=0;i<in.rows;++i)if(!std::isfinite(out.values[i]))return false;
 return true;
}

// Use the real, currently selected specialist coefficients. Never retain a
// second weight bank or offload training, checkpoint comparison or native mode.
template<std::size_t N,class X,class S,class Q>
inline std::array<double,N> rows(const X& x,const S& scales,const Q& weights,
                                 unsigned first=0,bool enable=true){
 constexpr auto terms=std::tuple_size<X>::value;
 static_assert(N<=6&&(terms==120||terms==17));
 static_assert(std::tuple_size<typename Q::value_type>::value==terms);
 std::array<double,N> y{};
 if(weights.size()<N||scales.size()<N||first>weights.size()-N||first>scales.size()-N)return y;
 const auto cpu=[&](){
  std::array<double,N> result{};
  for(unsigned k=0;k<N;++k){
   if(h30::active){
    std::array<double,terms> coefficients{},features{};
    for(unsigned j=0;j<terms;++j){coefficients[j]=weights[first+k][j];features[j]=x[j];}
    result[k]=h30::reduce(h30::h::Operation::Dot,coefficients.data(),terms,features.data());
   }else for(unsigned j=0;j<terms;++j)result[k]+=weights[first+k][j]*x[j];
   result[k]*=scales[first+k];
  }
  return result;
 };
 auto fn=enable?backend.load(std::memory_order_acquire):nullptr;
 if(fn){
  try{
   memory::CreativeBuffer<MtbSpecialistInput> staging(1);
   auto& in=staging.front();in.rows=N;in.terms=terms;
   std::copy(x.begin(),x.end(),in.features);
   for(unsigned k=0;k<N;++k){
    in.scale[k]=scales[first+k];
    std::copy(weights[first+k].begin(),weights[first+k].end(),in.weights[k]);
   }
   MtbSpecialistOutput out{};
   if(fn(in,out)){
    std::copy_n(out.values,N,y.begin());
    if(std::all_of(y.begin(),y.end(),[](double v){return std::isfinite(v);})){
     if(!h30::active){++completed;return y;}
     const auto reference=cpu();
     bool parity=true;for(unsigned k=0;k<N;++k)
      parity=parity&&std::isfinite(reference[k])&&std::abs(y[k]-reference[k])<=1e-13*(std::max)(1.,std::abs(reference[k]));
     if(parity){++completed;return reference;}
     ++fallbacks;return reference;
    }
   }
  }catch(...){ /* A failed optional backend must leave CPU inference usable. */ }
  ++fallbacks;
 }
 return cpu();
}
}
