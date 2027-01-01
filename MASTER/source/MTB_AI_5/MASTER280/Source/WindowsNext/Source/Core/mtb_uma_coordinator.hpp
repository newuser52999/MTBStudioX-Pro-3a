#pragma once
// Thread-safe transactions over the existing UMA ledger and fence retirement
// queue. MtbUmaMemoryManager stays the only byte ledger and
// FenceRetirementQueue the only deferred-release mechanism.
//
// Invariant (all under one mutex): every entry (reserved, committed or
// retiring) has exactly one ledger record of the same size, and bytes leave
// the ledger only when the resource has no pending GPU work.
//
// Resource deleters always run with the mutex released, so they may call back
// into the coordinator. A shared_ptr obtained from resource() keeps the memory
// alive after eviction; hold it only while recording or using the resource.
#include "gpu_fence_retirement.hpp"
#include "mtb_gpu_memory_pressure.hpp"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

namespace mtb::memory {

using Resource=std::shared_ptr<void>;
using Handle=gpu::UmaTicket;

enum class ReserveStatus : std::uint8_t {
 Ok,
 WaitForFence,  // victims are retiring; wait for wait_fence, then retry
 Refused        // cannot fit even after evicting everything eligible
};

struct CoordinatorTelemetry {
 UmaTelemetry ledger{};
 EffectiveUmaBudget budget{};
 std::uint64_t reserved_bytes=0,retiring_bytes=0;
 std::uint64_t reservations=0,rollbacks=0,refusals=0,fence_waits=0,evictions=0,
  factory_failures=0,cpu_fallbacks=0,stale_samples=0;
 dx12::BudgetFreshness dxgi=dx12::BudgetFreshness::Unavailable;
 std::optional<double> dxgi_ratio{};
};

class UmaCoordinator {
 enum class State : std::uint8_t { Reserved, Committed, Retiring };
 struct Entry {
  std::uint64_t serial=0,bytes=0,fence=0,tick=0;
  UmaDomain domain=UmaDomain::CpuHost;
  EvictionPriority priority=EvictionPriority::Normal;
  State state=State::Reserved;
  Resource resource;
 };
 struct Shared {
  std::mutex mutex;
  MtbUmaMemoryManager ledger;
  gpu::FenceRetirementQueue<std::uint64_t> queue;
  std::map<std::uint64_t,Entry> entries;
  std::uint64_t tick=0;
  CoordinatorTelemetry counters;
  bool open=false;
 };
 // Reservations hold the state weakly, so they may outlive the coordinator.
 std::shared_ptr<Shared> state_=std::make_shared<Shared>();
 using Graveyard=std::vector<Resource>; // destroyed after unlocking

 static void erase_released(Shared& s,Graveyard& dead){
  for(auto i=s.entries.begin();i!=s.entries.end();){
   if(i->second.state==State::Retiring&&!s.ledger.allocation_serial(i->first)){
    dead.push_back(std::move(i->second.resource));i=s.entries.erase(i);
   }else ++i;
  }
 }
 // Releases now if the GPU is done, otherwise queues behind the fence.
 // False when the fence value has not been signalled or the device is lost.
 static bool retire_entry(Shared& s,std::map<std::uint64_t,Entry>::iterator i,Graveyard& dead){
  Entry& e=i->second;
  if(s.queue.device_lost())return false;
  if(e.fence<=s.queue.last_completed()){
   dead.reserve(dead.size()+1);
   if(!s.ledger.release_allocation(i->first,e.serial))return false;
   dead.push_back(std::move(e.resource));s.entries.erase(i);return true;
  }
  std::uint64_t id=i->first;
  if(s.queue.retire(e.fence,id,gpu::UmaTicket{id,e.serial},&s.ledger)!=gpu::RetireStatus::Accepted)return false;
  e.state=State::Retiring;return true;
 }
 static bool evictable(const Shared& s,const Entry& e){
  return e.state==State::Committed&&e.priority!=EvictionPriority::CriticalPinned&&
   !s.queue.device_lost()&&e.fence<=s.queue.last_signalled();
 }
 struct Deficit { std::uint64_t total=0,gpu=0; };
 static Deficit deficit(const Shared& s,UmaDomain domain,std::uint64_t bytes){
  const auto t=s.ledger.telemetry();const auto b=s.ledger.budget();
  Deficit d;
  d.total=saturating_sub_u64(saturating_add_u64(t.total_allocated_bytes,bytes),b.effective_app_budget_bytes);
  if(domain==UmaDomain::GpuRender)
   d.gpu=saturating_sub_u64(saturating_add_u64(t.gpu_allocated_bytes,bytes),b.effective_gpu_cap_bytes);
  return d;
 }
 // LRU within priority, lowest priority first; never a higher priority than
 // the request. plan_eviction_for_allocation cannot exclude reserved, retiring
 // or unsignalled records, so the same ordering is applied to eligible ones.
 static ReserveStatus make_room(Shared& s,EvictionPriority priority,
                                Deficit need,std::uint64_t& wait_fence,Graveyard& dead){
  // Bytes already on their way out count towards the deficit.
  for(const auto& item:s.entries){
   const Entry& e=item.second;
   if(e.state!=State::Retiring)continue;
   need.total=saturating_sub_u64(need.total,e.bytes);
   if(e.domain==UmaDomain::GpuRender)need.gpu=saturating_sub_u64(need.gpu,e.bytes);
   wait_fence=(std::max)(wait_fence,e.fence);
  }
  std::vector<std::pair<std::uint64_t,const Entry*>> candidates;
  for(const auto& item:s.entries){
   const Entry& e=item.second;
   if(evictable(s,e)&&static_cast<unsigned>(e.priority)>=static_cast<unsigned>(priority))
    candidates.push_back({item.first,&e});
  }
  std::sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){
   const Entry& x=*a.second,&y=*b.second;
   if(x.priority!=y.priority)return static_cast<unsigned>(x.priority)>static_cast<unsigned>(y.priority);
   if(x.tick!=y.tick)return x.tick<y.tick;
   return x.serial<y.serial;
  });
  std::vector<std::uint64_t> victims;
  std::vector<char> picked(candidates.size(),0);
  const auto pick=[&](std::size_t i){
   const Entry& e=*candidates[i].second;
   picked[i]=1;victims.push_back(candidates[i].first);
   need.total=saturating_sub_u64(need.total,e.bytes);
   if(e.domain==UmaDomain::GpuRender)need.gpu=saturating_sub_u64(need.gpu,e.bytes);
   wait_fence=(std::max)(wait_fence,e.fence);
  };
  for(std::size_t i=0;i<candidates.size()&&need.gpu;++i)if(candidates[i].second->domain==UmaDomain::GpuRender)pick(i);
  for(std::size_t i=0;i<candidates.size()&&need.total;++i)if(!picked[i])pick(i);
  if(need.total||need.gpu)return ReserveStatus::Refused; // evict nothing in vain
  for(const auto id:victims)if(retire_entry(s,s.entries.find(id),dead))++s.counters.evictions;
  return ReserveStatus::Ok;
 }
public:
 // Move-only; rolls back unless commit() took it.
 class Reservation {
  friend class UmaCoordinator;
  std::weak_ptr<Shared> state_;
  Handle handle_{};
 public:
  ReserveStatus status=ReserveStatus::Refused;
  std::uint64_t wait_fence=0;
  UmaDomain domain=UmaDomain::CpuHost;
  Reservation()=default;
  Reservation(Reservation&& o)noexcept{*this=std::move(o);}
  Reservation& operator=(Reservation&& o)noexcept{
   if(this==&o)return *this;
   rollback();state_=std::move(o.state_);handle_=o.handle_;o.handle_={};
   status=o.status;wait_fence=o.wait_fence;domain=o.domain;o.status=ReserveStatus::Refused;return *this;
  }
  ~Reservation(){rollback();}
  explicit operator bool()const{return status==ReserveStatus::Ok&&handle_.allocation_id;}
  Handle handle()const{return handle_;}
  void rollback()noexcept{
   const auto s=state_.lock();
   if(!s||!handle_.allocation_id)return;
   const std::lock_guard<std::mutex> lock(s->mutex);
   const auto i=s->entries.find(handle_.allocation_id);
   if(i!=s->entries.end()&&i->second.state==State::Reserved&&
      s->ledger.release_allocation(i->first,i->second.serial)){s->entries.erase(i);++s->counters.rollbacks;}
   handle_={};
  }
 };

 UmaCoordinator()=default;
 UmaCoordinator(const UmaCoordinator&)=delete;
 UmaCoordinator& operator=(const UmaCoordinator&)=delete;
 // Resources the GPU may still be using are leaked, never freed early.
 ~UmaCoordinator(){
  Graveyard dead;
  {
   const std::lock_guard<std::mutex> lock(state_->mutex);
   static auto* parked=new std::vector<Resource>();
   static std::mutex parked_mutex;
   for(auto& item:state_->entries){
    Entry& e=item.second;
    if(e.fence>state_->queue.last_completed()){
     const std::lock_guard<std::mutex> park(parked_mutex);parked->push_back(std::move(e.resource));
    }else dead.push_back(std::move(e.resource));
   }
   state_->entries.clear();
  }
 }
 bool initialize(const UmaManagerConfig& config){
  const std::lock_guard<std::mutex> lock(state_->mutex);
  if(!state_->ledger.initialize(config))return false;
  state_->open=true;
  return state_->open;
 }

 Reservation reserve(UmaDomain domain,EvictionPriority priority,std::uint64_t bytes,std::string tag={}){
  Reservation out;out.domain=domain;
  Graveyard dead;
  {
   Shared& s=*state_;
   const std::lock_guard<std::mutex> lock(s.mutex);
   if(!s.open||!bytes)return out;
   // Shared across coordinators so tickets cannot alias another device.
   static std::atomic<std::uint64_t> ids{1};
   const auto id=ids.fetch_add(1,std::memory_order_relaxed);
   if(!id)return out;
   auto track=[&]{return s.ledger.track_allocation(id,tag,domain,priority,bytes,s.tick+1);};
   auto tracked=track();
   if(!tracked&&tracked.error().code==UmaErrorCode::BudgetExceeded){
    std::uint64_t fence=0;
    if(make_room(s,priority,deficit(s,domain,bytes),fence,dead)==ReserveStatus::Ok){
     tracked=track();
     if(!tracked){out.status=ReserveStatus::WaitForFence;out.wait_fence=fence;++s.counters.fence_waits;return out;}
    }
   }
   if(!tracked){++s.counters.refusals;return out;}
   Entry e;e.bytes=bytes;e.domain=domain;e.priority=priority;e.tick=++s.tick;
   e.serial=*s.ledger.allocation_serial(id);
   out.handle_={id,e.serial};
   try{s.entries.emplace(id,std::move(e));}
   catch(...){static_cast<void>(s.ledger.release_allocation(id,out.handle_.serial));throw;}
   ++s.counters.reservations;
   out.state_=state_;out.status=ReserveStatus::Ok;
  }
  return out;
 }
 // Returns an empty handle (and the reservation rolls back) on misuse.
 Handle commit(Reservation&& reservation,Resource resource){
  Reservation taken=std::move(reservation);
  Handle out{};
  {
   const std::lock_guard<std::mutex> lock(state_->mutex);
   const auto i=state_->entries.find(taken.handle_.allocation_id);
   if(resource&&taken.state_.lock()==state_&&i!=state_->entries.end()&&i->second.serial==taken.handle_.serial&&i->second.state==State::Reserved){
    i->second.resource=std::move(resource);i->second.state=State::Committed;
    out=taken.handle_;taken.handle_={};
   }
  }
  return out;
 }
 // Empty once evicted or released: recreate the resource.
 Resource resource(Handle h){
  const std::lock_guard<std::mutex> lock(state_->mutex);
  const auto i=state_->entries.find(h.allocation_id);
  if(i==state_->entries.end()||i->second.serial!=h.serial||i->second.state!=State::Committed)return {};
  i->second.tick=++state_->tick;
  static_cast<void>(state_->ledger.touch_allocation(h.allocation_id,state_->tick));
  return i->second.resource;
 }
 // Records that GPU work finishing at `fence` uses the resource. Returns the
 // resource atomically, so it cannot be evicted between lookup and marking.
 Resource use(Handle h,std::uint64_t fence){
  const std::lock_guard<std::mutex> lock(state_->mutex);
  const auto i=state_->entries.find(h.allocation_id);
  if(i==state_->entries.end()||i->second.serial!=h.serial||i->second.state!=State::Committed)return {};
  if(fence==(std::numeric_limits<std::uint64_t>::max)())return {};
  i->second.fence=(std::max)(i->second.fence,fence);i->second.tick=++state_->tick;
  static_cast<void>(state_->ledger.touch_allocation(h.allocation_id,state_->tick));
  return i->second.resource;
 }
 // Refused while the last use has not been signalled; signal first.
 bool release(Handle h){
  Graveyard dead;
  const std::lock_guard<std::mutex> lock(state_->mutex);
  const auto i=state_->entries.find(h.allocation_id);
  if(i==state_->entries.end()||i->second.serial!=h.serial||i->second.state!=State::Committed)return false;
  return retire_entry(*state_,i,dead);
 } // lock is destroyed before dead
 bool signalled(std::uint64_t value){
  const std::lock_guard<std::mutex> lock(state_->mutex);
  return state_->queue.note_signalled(value)==gpu::SignalStatus::Accepted;
 }
 // Feed ID3D12Fence::GetCompletedValue(). UINT64_MAX marks the device lost.
 gpu::CollectStatus completed(std::uint64_t value){
  Graveyard dead;
  const std::lock_guard<std::mutex> lock(state_->mutex);
  const auto result=state_->queue.collect(value,&state_->ledger);
  erase_released(*state_,dead);
  return result.status;
 }
 // Only after the device has been destroyed (or the queue is idle).
 void release_all_after_teardown(){
  Graveyard dead;
  const std::lock_guard<std::mutex> lock(state_->mutex);
  static_cast<void>(state_->queue.release_all_after_idle(state_->queue.last_signalled(),&state_->ledger,true));
  for(auto i=state_->entries.begin();i!=state_->entries.end();){
   if(i->second.state==State::Reserved){++i;continue;} // owner still holds it
   static_cast<void>(state_->ledger.release_allocation(i->first,i->second.serial));
   dead.push_back(std::move(i->second.resource));i=state_->entries.erase(i);
  }
 }

 struct Allocation { Handle handle{}; UmaDomain domain=UmaDomain::CpuHost; ReserveStatus status=ReserveStatus::Refused; std::uint64_t wait_fence=0; };
 // Reserve, then create outside the lock. A null result or exception from the
 // factory rolls the reservation back, evicts that many bytes and retries.
 // GpuRender falls back to cpu_factory (CpuHost) when the GPU route fails.
 Allocation allocate(UmaDomain domain,EvictionPriority priority,std::uint64_t bytes,
                     const std::function<Resource()>& factory,const std::function<Resource()>& cpu_factory={},
                     unsigned attempts=3){
  Allocation out;out.domain=domain;
  for(unsigned n=0;n<attempts&&factory;++n){
   Reservation r=reserve(domain,priority,bytes);
   out.status=r.status;out.wait_fence=r.wait_fence;
   if(!r)break;
   Resource made;
   try{made=factory();}catch(...){}
   if(made){out.handle=commit(std::move(r),std::move(made));out.status=ReserveStatus::Ok;return out;}
   r.rollback();out.status=ReserveStatus::Refused;
   {
    Graveyard dead;
    const std::lock_guard<std::mutex> lock(state_->mutex);
    ++state_->counters.factory_failures;
    std::uint64_t fence=0;
    Deficit need{bytes,domain==UmaDomain::GpuRender?bytes:0};
    if(make_room(*state_,priority,need,fence,dead)!=ReserveStatus::Ok)break;
   }
  }
  if(out.status==ReserveStatus::WaitForFence||domain!=UmaDomain::GpuRender||!cpu_factory)return out;
  Reservation r=reserve(UmaDomain::CpuHost,priority,bytes);
  if(!r)return out;
  Resource made;
  try{made=cpu_factory();}catch(...){}
  if(!made)return out;
  out.handle=commit(std::move(r),std::move(made));out.domain=UmaDomain::CpuHost;out.status=ReserveStatus::Ok;
  const std::lock_guard<std::mutex> lock(state_->mutex);
  ++state_->counters.cpu_fallbacks;
  return out;
 }

 // host: query_host_uma_snapshot(..., true). Only a Live local sample changes
 // the GPU allowance. Usage not tracked here is subtracted from the budget.
 bool observe(UmaPlatformSnapshot host,const dx12::MemoryPressureReading& reading){
  const std::lock_guard<std::mutex> lock(state_->mutex);
  Shared& s=*state_;
  if(!s.open)return false;
  std::uint64_t committed=0,committed_gpu=0;
  for(const auto& item:s.entries)if(item.second.state!=State::Reserved){
   committed+=item.second.bytes;
   if(item.second.domain==UmaDomain::GpuRender)committed_gpu+=item.second.bytes;
  }
  host.tracked_app_resident_bytes=host.os_available_known
   ?(std::min)(committed,saturating_sub_u64(host.physical_ram_bytes,host.os_available_ram_bytes)):0;
  s.counters.dxgi=reading.local.freshness;
  s.counters.dxgi_ratio=dx12::evaluate_memory_pressure(reading).effective_ratio;
  const auto previous=s.ledger.budget();
  if(reading.local.freshness==dx12::BudgetFreshness::Live){
   host.live_gpu_budget_bytes=saturating_sub_u64(reading.local.budget_bytes,
    saturating_sub_u64(reading.local.usage_bytes,committed_gpu));
  }else{
   ++s.counters.stale_samples;
   if(previous.live_gpu_budget)host.live_gpu_budget_bytes=previous.effective_gpu_cap_bytes;
  }
  return static_cast<bool>(s.ledger.update_platform_snapshot(host));
 }
 // Evicts until the ledger fits the current budget. WaitForFence if retiring.
 ReserveStatus relieve(std::uint64_t& wait_fence){
  Graveyard dead;
  const std::lock_guard<std::mutex> lock(state_->mutex);
  wait_fence=0;
  Deficit need=deficit(*state_,UmaDomain::GpuRender,0);
  if(!need.total&&!need.gpu)return ReserveStatus::Ok;
  const auto made=make_room(*state_,EvictionPriority::High,need,wait_fence,dead);
  if(made!=ReserveStatus::Ok)return made;
  need=deficit(*state_,UmaDomain::GpuRender,0);
  return need.total||need.gpu?ReserveStatus::WaitForFence:ReserveStatus::Ok;
 }
 CoordinatorTelemetry telemetry()const{
  const std::lock_guard<std::mutex> lock(state_->mutex);
  CoordinatorTelemetry t=state_->counters;
  t.ledger=state_->ledger.telemetry();t.budget=state_->ledger.budget();
  for(const auto& item:state_->entries){
   if(item.second.state==State::Reserved)t.reserved_bytes+=item.second.bytes;
   if(item.second.state==State::Retiring)t.retiring_bytes+=item.second.bytes;
  }
  return t;
 }
};

} // namespace mtb::memory
