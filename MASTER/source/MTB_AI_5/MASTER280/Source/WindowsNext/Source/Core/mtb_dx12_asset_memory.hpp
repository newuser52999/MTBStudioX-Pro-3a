#pragma once
#include "mtb_driver_monitor.hpp"
#include <dxgi1_4.h>
#include <d3d12.h>
#include <wrl/client.h>
namespace mtb::memory {
// Attach the reservation to the COM object's lifetime. The staging cache,
// descriptor table and copy queue may all drop their references separately.
class Dx12AssetCharge final:public IUnknown {
 std::atomic<ULONG> refs_{1};
 Handle ticket_{};
 static constexpr GUID key={0x4e0fb3be,0xd3d0,0x4956,{0x9d,0xbc,0x19,0x21,0x45,0x83,0x37,0x2e}};
 explicit Dx12AssetCharge(Handle h):ticket_(h){}
 ~Dx12AssetCharge(){shared_pool().release(ticket_);}
public:
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** p)override{
  if(!p)return E_POINTER;
  *p=nullptr;if(!IsEqualIID(id,IID_IUnknown))return E_NOINTERFACE;
  *p=static_cast<IUnknown*>(this);AddRef();return S_OK;
 }
 ULONG STDMETHODCALLTYPE AddRef()override{return ++refs_;}
 ULONG STDMETHODCALLTYPE Release()override{
  auto left=--refs_;if(!left)delete this;return left;
 }
 static HRESULT create(ID3D12Device* device,const D3D12_HEAP_PROPERTIES& heap,
                       const D3D12_RESOURCE_DESC& desc,D3D12_RESOURCE_STATES state,
                       Microsoft::WRL::ComPtr<ID3D12Resource>& result)noexcept try{
  D3D12_FEATURE_DATA_ARCHITECTURE arch{};
  const bool uma=SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE,&arch,sizeof(arch)))&&arch.UMA;
  UmaCoordinator::Reservation reservation;
  if(uma){
   auto& pool=shared_pool();
   driver_monitor().poll(device);
   auto budget=pool.telemetry().budget;
   auto bytes=device->GetResourceAllocationInfo(0,1,&desc).SizeInBytes;
   if(!bytes||bytes==UINT64_MAX)return E_INVALIDARG;
   // With no DXGI sample keep the host charge without inventing a GPU cap.
   reservation=pool.reserve(budget.live_gpu_budget?UmaDomain::GpuRender:UmaDomain::CpuHost,
    EvictionPriority::CriticalPinned,bytes,heap.Type==D3D12_HEAP_TYPE_UPLOAD?"DX12 upload":heap.Type==D3D12_HEAP_TYPE_READBACK?"DX12 readback":"DX12 texture");
   if(!reservation)return E_OUTOFMEMORY;
  }
  Microsoft::WRL::ComPtr<ID3D12Resource> resource;
  auto hr=device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,IID_PPV_ARGS(resource.GetAddressOf()));
  if(FAILED(hr))return hr;
  if(uma){
   auto h=shared_pool().commit(std::move(reservation),std::make_shared<char>());
   if(!h.allocation_id)return E_OUTOFMEMORY;
   auto* owner=new(std::nothrow) Dx12AssetCharge(h);
   if(!owner){shared_pool().release(h);return E_OUTOFMEMORY;}
   hr=resource->SetPrivateDataInterface(key,owner);owner->Release();
   if(FAILED(hr))return hr;
  }
  result=std::move(resource);return S_OK;
 }catch(...){return E_OUTOFMEMORY;}
};
}
