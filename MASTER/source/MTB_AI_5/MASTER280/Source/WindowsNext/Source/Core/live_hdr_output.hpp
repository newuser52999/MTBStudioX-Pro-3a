#pragma once
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cmath>
namespace mtb::live {
inline constexpr auto pq_space=DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
inline constexpr auto sdr_space=DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
inline constexpr auto pq_format=DXGI_FORMAT_R10G10B10A2_UNORM;
inline constexpr auto sdr_format=DXGI_FORMAT_R8G8B8A8_UNORM;
inline bool hdr_output(IDXGISwapChain3* chain){
 Microsoft::WRL::ComPtr<IDXGIOutput> output;
 Microsoft::WRL::ComPtr<IDXGIOutput6> hdr;
 DXGI_OUTPUT_DESC1 desc{};
 return chain&&SUCCEEDED(chain->GetContainingOutput(&output))&&SUCCEEDED(output.As(&hdr))&&
     SUCCEEDED(hdr->GetDesc1(&desc))&&desc.AttachedToDesktop&&desc.ColorSpace==pq_space;
}
inline bool set_space(IDXGISwapChain3* chain,bool hdr){
 const auto space=hdr?pq_space:sdr_space;
 UINT support=0;
 return SUCCEEDED(chain->CheckColorSpaceSupport(space,&support))&&
     (support&DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)&&SUCCEEDED(chain->SetColorSpace1(space));
}
}
