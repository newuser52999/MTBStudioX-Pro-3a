// © 2026 MTBSTUDIOX
#pragma once
#include "mtb_specialist_dispatch.hpp"
namespace mtb::ai::creative::proc {
using Backend=bool (*)(double*,unsigned,unsigned);
inline std::atomic<Backend> backend{nullptr};
inline std::atomic<unsigned long long> completed[OpCount]{},fallbacks{0};
using Buffer=memory::CreativeBuffer<double>;
inline bool launch(MtbHipProc fn,int wave,double* data,unsigned n,unsigned op,bool hardware){
 if(!fn||!data||!n||n>mtbBatchLimit||!mtbStride(op)||(wave!=32&&wave!=64))return false;
 auto& service=memory::engine_memory();
 auto t=service.telemetry().coordinator;
 if(!t.budget.live_gpu_budget||t.ledger.pressure_level==memory::PressureLevel::Critical)return false;
 const auto bytes=((n*mtbStride(op)+1)*sizeof(double)+65535)&~std::size_t(65535);
 const auto floor=t.ledger.pressure_level==memory::PressureLevel::Elevated?6:4;
 if(memory::saturating_sub_u64(t.budget.effective_app_budget_bytes,t.ledger.total_allocated_bytes)
     <floor*memory::kBytesPerGiB+bytes)return false;
 memory::MemoryRequest q;
 q.domain=memory::UmaDomain::GpuRender;q.subsystem=memory::Subsystem::AiWorkspace;
 q.bytes=bytes;q.tag="gfx1150 procedural scratch";
 auto lease=service.allocate(q,[]{return std::make_shared<char>();});
 if(!lease.lease)return false;
 MtbHipReport report{};
 if(fn(data,n,op,&report)||report.width!=wave||data[n*mtbStride(op)]!=wave)return false;
 report.device[255]=0;
 return !hardware||std::string_view(report.device).find("890M")!=std::string_view::npos;
}
// Keep output private until the whole launch succeeds. Each caller owns its
// CPU inputs independently, including stateful audio from the room filter.
template<class Pack>
bool run(Buffer& b,unsigned op,std::size_t n,Pack pack){
 auto fn=backend.load();
 if(!fn||!mtbStride(op)||!n||n>mtbBatchLimit)return false;
 auto stride=mtbStride(op);
 try{
  b.resize(n*stride+1);b.back()=0;
  for(std::size_t i=0;i<n;++i)pack(i,b.data()+stride*i);
  if(fn(b.data(),unsigned(n),op)){
   const unsigned fields=op==Face?3:op==PoseDQ?6:(op==StereoPCM||op==SpatialPCM||op==ScharrXY)?2:1;
   bool ok=true;
   for(std::size_t i=0;i<n&&ok;++i)for(unsigned j=0;j<fields;++j){
    const auto v=b[i*stride+j];
    if(!std::isfinite(v)||((op==StereoPCM||op==SpatialPCM)&&(std::abs(v)>32767||v!=std::trunc(v))))ok=false;
   }
   if(ok){++completed[op];return true;}
  }
 }catch(...){}
 Buffer{}.swap(b);++fallbacks;return false;
}
}
