// Read-only capability and budget probe. Detection is not inference validation.
// DXGI local/nonlocal are OS budget views; do not add them to installed RAM.
#include <cstdint>
#include <iostream>
#if defined(_WIN32) && __has_include(<dxgi1_6.h>) && __has_include(<d3d12.h>)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi1_6.h>
#include <d3d12.h>
#include <wrl/client.h>
#if defined(MTB_H27_EXISTING_NPU)
#include "npu_detection.hpp"
#endif
struct Budget {bool ok=false;std::uint64_t cap=0,usage=0;};
struct Gpu {const char* detected="null";Budget local,nonlocal;};
static Gpu radeon() {
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory1> f;
    if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(f.GetAddressOf()))))return {};
    for(UINT i=0;;++i){
        ComPtr<IDXGIAdapter1> a;
        HRESULT hr=f->EnumAdapters1(i,a.GetAddressOf());
        if(hr==DXGI_ERROR_NOT_FOUND)return {"false",{},{}};
        if(FAILED(hr))return {};
        DXGI_ADAPTER_DESC1 d{};
        if(FAILED(a->GetDesc1(&d)))return {};
        if(d.VendorId==0x1002U && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)){
            ComPtr<ID3D12Device> device;
            if(SUCCEEDED(D3D12CreateDevice(a.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(device.GetAddressOf())))){
                Gpu result{"true",{},{}};
                ComPtr<IDXGIAdapter3> a3;
                if(SUCCEEDED(a.As(&a3))){
                    DXGI_QUERY_VIDEO_MEMORY_INFO m{};
                    if(SUCCEEDED(a3->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&m)))
                        result.local={true,m.Budget,m.CurrentUsage};
                    if(SUCCEEDED(a3->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL,&m)))
                        result.nonlocal={true,m.Budget,m.CurrentUsage};
                }
                return result;
            }
        }
    }
}
static const char* npu(){
#if defined(MTB_H27_EXISTING_NPU)
    switch(mtb::detect_npu()){
    case mtb::NpuStatus::Detected:return "true";
    case mtb::NpuStatus::NotDetected:return "false";
    default:return "null";
    }
#else
    return "null";
#endif
}
static void number(bool ok,std::uint64_t value){if(ok)std::cout<<value;else std::cout<<"null";}
int main(){
    const auto gpu=radeon();MEMORYSTATUSEX m{};m.dwLength=static_cast<DWORD>(sizeof(m));const bool memory=GlobalMemoryStatusEx(&m)!=0;
    std::cout<<"{\"cpu\":true,\"amd_d3d12\":"<<gpu.detected<<",\"npu_dxcore\":"<<npu()<<",\"probe\":\"windows\",\"inference\":\"cpu_only\",\"system_usable_bytes\":";
    number(memory,m.ullTotalPhys);std::cout<<",\"system_available_bytes\":";number(memory,m.ullAvailPhys);
    std::cout<<",\"dxgi_local_budget\":";number(gpu.local.ok,gpu.local.cap);std::cout<<",\"dxgi_local_usage\":";number(gpu.local.ok,gpu.local.usage);
    std::cout<<",\"dxgi_nonlocal_budget\":";number(gpu.nonlocal.ok,gpu.nonlocal.cap);std::cout<<",\"dxgi_nonlocal_usage\":";number(gpu.nonlocal.ok,gpu.nonlocal.usage);
    std::cout<<"}\n";
}
#else
int main(){
    std::cout<<"{\"cpu\":true,\"amd_d3d12\":null,\"npu_dxcore\":null,\"probe\":\"unsupported_platform\",\"inference\":\"cpu_only\","
    "\"system_usable_bytes\":null,\"system_available_bytes\":null,\"dxgi_local_budget\":null,\"dxgi_local_usage\":null,"
    "\"dxgi_nonlocal_budget\":null,\"dxgi_nonlocal_usage\":null}\n";
}
#endif
