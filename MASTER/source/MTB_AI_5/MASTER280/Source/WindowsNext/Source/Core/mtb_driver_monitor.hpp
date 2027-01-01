#pragma once
#include "mtb_shared_pool.hpp"
#ifdef _WIN32
#include <dxgi1_4.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <psapi.h>
#endif
namespace mtb::memory {
struct DriverStatus {
 std::uint64_t sequence=0,usage=0,budget=0,working_set=0,private_commit=0,available=0;
 bool live=false,process_known=false,host_known=false,constrained=false,notifications=false;
};
class DriverPolicy {
 dx12::MemoryPressureController controller_;
 DriverStatus last_;
 unsigned missed_=0;
public:
 DriverStatus update(dx12::MemoryPressureReading r,const UmaPlatformSnapshot& host){
  if(!r.uma||!r.sequence||r.sequence<=last_.sequence)return last_;
  auto& s=last_;
  s.sequence=r.sequence;
  s.host_known=host.os_available_known;s.available=host.os_available_ram_bytes;
  s.live=r.local.freshness==dx12::BudgetFreshness::Live&&r.local.budget_bytes;
  auto decision=controller_.observe(r);
  if(s.live){
   s.usage=r.local.usage_bytes;s.budget=r.local.budget_bytes;missed_=0;
   if(decision==dx12::PressureDecision::RecoverQuality)s.constrained=false;
   if(s.usage>=s.budget||decision==dx12::PressureDecision::ReduceQuality)s.constrained=true;
  }else{
   if(missed_<3)++missed_;
   if(missed_>=3)s.constrained=true;
  }
  if(s.host_known&&s.available<kBytesPerGiB)s.constrained=true;
  return s;
 }
};
#ifdef _WIN32
// One current UMA adapter per process. Replace the notification registration
// when switching adapters. Never credit non-local memory as additional RAM.
class DriverMonitor {
 std::mutex lock_;
 Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter_;
 LUID luid_{};
 HANDLE event_=nullptr;
 DWORD cookie_=0;
 ULONGLONG next_=0;
 DriverPolicy policy_;
 DriverStatus current_;
 void detach(){
  if(event_){adapter_->UnregisterVideoMemoryBudgetChangeNotification(cookie_);CloseHandle(event_);event_=nullptr;}
  adapter_.Reset();
 }
 void attach(LUID id){
  detach();luid_=id;
  Microsoft::WRL::ComPtr<IDXGIFactory4> f;
  if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(f.GetAddressOf())))||
     FAILED(f->EnumAdapterByLuid(id,IID_PPV_ARGS(adapter_.GetAddressOf()))))return;
  event_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
  if(event_&&FAILED(adapter_->RegisterVideoMemoryBudgetChangeNotificationEvent(event_,&cookie_))){
   CloseHandle(event_);event_=nullptr;
  }
 }
public:
 ~DriverMonitor(){detach();}
 DriverStatus poll(ID3D12Device* d,bool force=false){
  if(!d)return {};
  std::lock_guard<std::mutex> guard(lock_);
  auto now=GetTickCount64();
  auto id=d->GetAdapterLuid();
  bool changed=id.HighPart!=luid_.HighPart||id.LowPart!=luid_.LowPart;
  bool notified=event_&&WaitForSingleObject(event_,0)==WAIT_OBJECT_0;
  if(!force&&!changed&&!notified&&now<next_)return current_;
  if(changed){policy_=DriverPolicy();current_={};}
  if(changed||!adapter_)attach(id);
  next_=now+1000;
  dx12::MemoryPressureReading r;r.uma=true;r.sequence=current_.sequence+1;
  DXGI_QUERY_VIDEO_MEMORY_INFO info{};
  if(adapter_&&SUCCEEDED(adapter_->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info))&&info.Budget)
   r.local={info.Budget,info.CurrentUsage,dx12::BudgetFreshness::Live};
  else r.local.freshness=dx12::BudgetFreshness::Stale;
  auto host=query_host_uma_snapshot(kDefaultHx470PhysicalBytes,kDefaultOsReservedBytes,true);
  // The ledger accounts for overlapping tracked bytes. Process counters
  // are diagnostics only and must not be subtracted a second time.
  shared_pool().observe(host,r);
  current_=policy_.update(r,host);current_.notifications=event_!=nullptr;
  PROCESS_MEMORY_COUNTERS_EX p{};p.cb=sizeof(p);
  current_.process_known=K32GetProcessMemoryInfo(GetCurrentProcess(),
      reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&p),sizeof(p))!=FALSE;
  current_.private_commit=p.PrivateUsage;current_.working_set=p.WorkingSetSize;
  return current_;
 }
};
inline DriverMonitor& driver_monitor(){static DriverMonitor instance;return instance;}
#endif
}
