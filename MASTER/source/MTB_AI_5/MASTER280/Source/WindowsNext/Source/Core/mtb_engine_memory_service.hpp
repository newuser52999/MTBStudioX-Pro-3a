#pragma once
#include "mtb_shared_pool.hpp"
#include <array>
#include <thread>

namespace mtb::memory {
enum class Subsystem { AiWeights, AiWorkspace, KvCache, TextureStreaming, Geometry, Staging, ShaderResources, Count };
enum class MemoryStatus { Ok, Cancelled, FactoryFailed, OutOfBudget, Invalid };
struct MemoryRequest {
 Subsystem subsystem=Subsystem::Staging;
 UmaDomain domain=UmaDomain::CpuHost;
 EvictionPriority priority=EvictionPriority::CriticalPinned;
 std::uint64_t bytes=0;
 std::string tag;
 const std::atomic<bool>* cancel=nullptr;
 bool device_bound=false;
};
struct EngineMemoryConfig {
 UmaManagerConfig ledger;
 std::uint64_t low_memory_threshold=0;
 static EngineMemoryConfig for_physical_memory(std::uint64_t n){
  EngineMemoryConfig c;c.ledger.platform.physical_ram_bytes=n;return c;
 }
};
constexpr auto subsystem_count=static_cast<std::size_t>(Subsystem::Count);
struct EngineMemoryTelemetry {
 CoordinatorTelemetry coordinator;
 struct Counter{std::uint64_t used=0;};
 std::array<Counter,subsystem_count> subsystem{};
};
class EngineMemoryService {
 struct State{
  std::shared_ptr<UmaCoordinator> pool;
  std::atomic<std::uint64_t> device{1};
  std::array<std::atomic<std::uint64_t>,subsystem_count> charged{};
  explicit State(std::shared_ptr<UmaCoordinator> p):pool(std::move(p)){
   for(auto& v:charged)v.store(0);
  }
 };
 std::shared_ptr<State> state_;
 struct Allocation {
  std::shared_ptr<State> state;
  Handle ticket{};
  Resource object;
  std::uint64_t generation=0,bytes=0;
  std::size_t slot=0;
  ~Allocation(){
   object.reset();
   if(ticket.allocation_id){
    state->pool->release(ticket);
    state->charged[slot].fetch_sub(bytes);
   }
  }
 };
public:
 using Key=std::weak_ptr<Allocation>;
 class Lease {
  friend class EngineMemoryService;
  std::shared_ptr<Allocation> p_;
 public:
  Lease()=default;Lease(Lease&&)=default;Lease& operator=(Lease&&)=default;
  explicit operator bool()const noexcept{return bool(p_);}
  bool exclusive()const{return p_.use_count()==1;}
  Key handle()const{return p_;}
  void reset(){p_.reset();}
 };
 struct Reservation {
  std::shared_ptr<State> state;
  UmaCoordinator::Reservation pending;
  MemoryRequest request;
  std::uint64_t generation=0;
  MemoryStatus status=MemoryStatus::Invalid;
  explicit operator bool()const{return status==MemoryStatus::Ok&&bool(pending);}
 };
 struct ResultLease{MemoryStatus status;Lease lease;};
 EngineMemoryService():state_(std::make_shared<State>(std::shared_ptr<UmaCoordinator>(&shared_pool(),[](auto*){}))){}
 // Only for independent engine instances and isolated budget tests. Production
 // binds to the same shared_pool as pixels, physics, knowledge and audio.
 bool initialize(const EngineMemoryConfig& c){
  if(state_.use_count()!=1)return false;
  auto p=std::make_shared<UmaCoordinator>();
  if(!p->initialize(c.ledger))return false;
  state_=std::make_shared<State>(p);return true;
 }
 bool observe(UmaPlatformSnapshot h,const dx12::MemoryPressureReading& d){return state_->pool->observe(h,d);}
 EngineMemoryTelemetry telemetry()const{
  EngineMemoryTelemetry t;t.coordinator=state_->pool->telemetry();
  for(std::size_t i=0;i<subsystem_count;i++)t.subsystem[i].used=state_->charged[i].load();
  return t;
 }
 std::uint64_t advance_device_generation(){return ++state_->device;}
 Reservation reserve(const MemoryRequest& q){
  Reservation r;
  if(!q.bytes||std::size_t(q.subsystem)>=subsystem_count)return r;
  if(q.cancel&&q.cancel->load()){r.status=MemoryStatus::Cancelled;return r;}
  r.state=state_;r.request=q;
  if(q.device_bound||q.domain==UmaDomain::GpuRender)r.generation=state_->device.load();
  // Only the owner knows all queue uses. Never evict automatically.
  r.pending=state_->pool->reserve(q.domain,EvictionPriority::CriticalPinned,q.bytes,q.tag);
  r.status=r.pending?MemoryStatus::Ok:MemoryStatus::OutOfBudget;
  return r;
 }
 Lease commit(Reservation r,Resource object){
  Lease l;
  if(!r||r.state!=state_||!object||(r.request.cancel&&r.request.cancel->load())||
      (r.generation&&r.generation!=state_->device.load()))return l;
  auto a=std::make_shared<Allocation>();a->state=state_;a->object=std::move(object);
  a->generation=r.generation;a->slot=std::size_t(r.request.subsystem);a->bytes=r.request.bytes;
  a->ticket=state_->pool->commit(std::move(r.pending),std::make_shared<unsigned char>(0));
  if(!a->ticket.allocation_id)return l;
  state_->charged[a->slot].fetch_add(a->bytes);l.p_=std::move(a);return l;
 }
 template<class F> ResultLease allocate(const MemoryRequest& q,F factory){
  auto r=reserve(q);if(!r)return {r.status,{}};
  try{
   auto value=factory();
   if(q.cancel&&q.cancel->load())return {MemoryStatus::Cancelled,{}};
   auto l=commit(std::move(r),std::move(value));
   return {l?MemoryStatus::Ok:MemoryStatus::FactoryFailed,std::move(l)};
  }catch(...){return {MemoryStatus::FactoryFailed,{}};}
 }
 // Aliasing ownership pins the ledger entry for callers retaining a view
 // beyond eviction, an inference session or service destruction.
 Resource resource(Key k)const{
  auto a=k.lock();
  if(!a||a->state!=state_||(a->generation&&a->generation!=state_->device.load()))return {};
  return Resource(a,a->object.get());
 }
};
inline EngineMemoryService& engine_memory(){static EngineMemoryService service;return service;}
}
