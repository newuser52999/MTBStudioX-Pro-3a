#pragma once
#include "mtb_uma_coordinator.hpp"
#include <new>
#include <type_traits>

namespace mtb::memory {
// Pinned CPU allocations share one process ledger. GPU callers retain their
// own fence domain and return tickets only after a confirmed drain.
inline UmaCoordinator& shared_pool(){
 struct Pool {
  UmaCoordinator ledger;
  Pool(){
   UmaManagerConfig c;
   // Host budget only until the renderer confirms UMA via DX12. Do not
   // assume that reported GPU memory is additional physical memory.
   c.platform=query_host_uma_snapshot(kDefaultHx470PhysicalBytes,kDefaultOsReservedBytes,true);
   c.platform.os_reserved_floor_bytes=(std::min)(c.platform.os_reserved_floor_bytes,c.platform.physical_ram_bytes/4);
   if(!ledger.initialize(c))throw std::bad_alloc();
  }
 };
 // The AppShell may own globals whose first allocation happens long
 // after construction. Keep the ledger alive for their static destructors.
 static Pool* const pool=new Pool;
 return pool->ledger;
}
enum class PoolUse { Pixels, Physics, Audio, Model, Scratch, Knowledge, Creative };
template<class T,PoolUse Use> struct PoolAllocator {
 using value_type=T;
 using is_always_equal=std::true_type;
 template<class U>struct rebind{using other=PoolAllocator<U,Use>;};
 PoolAllocator()=default;
 template<class U>PoolAllocator(const PoolAllocator<U,Use>&)noexcept{}
 struct alignas((std::max)(alignof(T),alignof(Handle))) Prefix{Handle h;};
 T* allocate(std::size_t n){
  if(n>(SIZE_MAX-sizeof(Prefix))/sizeof(T))throw std::bad_array_new_length();
  const auto bytes=sizeof(Prefix)+n*sizeof(T);
  constexpr const char* names[]={"preview pixels","MTBX bodies","audio ring","model weights","scratch","knowledge index","creative buffers"};
  constexpr auto domain=Use==PoolUse::Audio?UmaDomain::MediaCodec:Use==PoolUse::Model?UmaDomain::NpuWeights:UmaDomain::CpuHost;
  auto& ledger=shared_pool();
  auto reservation=ledger.reserve(domain,EvictionPriority::CriticalPinned,bytes,names[static_cast<unsigned>(Use)]);
  if(!reservation)throw std::bad_alloc();
  auto* raw=::operator new(bytes,std::align_val_t(alignof(Prefix)));
  Resource owner(raw,[](void* p){::operator delete(p,std::align_val_t(alignof(Prefix)));});
  auto h=ledger.commit(std::move(reservation),std::move(owner));
  if(!h.allocation_id)throw std::bad_alloc();
  auto* prefix=new(raw) Prefix{h};
  return reinterpret_cast<T*>(prefix+1);
 }
 void deallocate(T* p,std::size_t)noexcept{
  if(!p)return;
  auto h=reinterpret_cast<Prefix*>(reinterpret_cast<unsigned char*>(p)-sizeof(Prefix))->h;
  shared_pool().release(h);
 }
 template<class U>bool operator==(const PoolAllocator<U,Use>&)const noexcept{return true;}
 template<class U>bool operator!=(const PoolAllocator<U,Use>&)const noexcept{return false;}
};
template<class T,PoolUse U>using PoolVector=std::vector<T,PoolAllocator<T,U>>;

template<class T> using CreativeBuffer=PoolVector<T,PoolUse::Creative>;
template<class T,class... A>
std::shared_ptr<T> creative_model(A&&... a){
 return std::allocate_shared<T>(PoolAllocator<T,PoolUse::Creative>{},std::forward<A>(a)...);
}
}
