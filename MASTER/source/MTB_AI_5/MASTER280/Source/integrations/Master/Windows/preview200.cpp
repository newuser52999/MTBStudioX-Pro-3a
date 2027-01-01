// © 2026 MTBSTUDIOX. One bounded batch from the checked V9 catalogue.
// Input and output are pixels through anonymous pipes, never project paths.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>
#include "metrics.hpp"
#include "cpu_upscale.hpp"
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include "dx12_uma.hpp"
#include "dx12_resize_execute.hpp"
#include <d3dcompiler.h>
#include "shader200.hpp"
#endif

using Frame=std::vector<std::uint8_t>;
constexpr unsigned w=256,h=144,dw=w*2,dh=h*2;
constexpr size_t bytes=w*h*4;
struct Report{
 unsigned id=0,vendor=0,reused=0;
 std::uint64_t driver=0,budget=0,allocation=0;
 studio120::Frames frames;
 std::array<unsigned,8> error{};
};

#ifdef _WIN32
static int gpu(const std::vector<Frame>& src,std::vector<Frame>& out,Report& r){
 using namespace mtb;
 if(!SetEnvironmentVariableW(L"MTB_DX12_REQUIRE_RADEON_890M",L"1"))return 10;
 Dx12Device dev;
 if(!dev.start()||!is_radeon_890m(dev))return 11;
 DXGI_ADAPTER_DESC1 desc{};
 LARGE_INTEGER driver{};
 if(!dev.describe(desc,driver))return 12;
 r.vendor=desc.VendorId;r.id=desc.DeviceId;r.driver=driver.QuadPart;
 const auto mem=read_uma_memory(dev);
 r.budget=mem.budget;r.allocation=dx12_uma_bytes(dev.device(),UmaWork::Resize,w,h,dw,dh);
 if(!r.allocation||!mem.permits(r.allocation,bytes*(src.size()*5+4)))return 13;
 Microsoft::WRL::ComPtr<ID3DBlob> code;
 if(FAILED(D3DCompile(shader200,sizeof(shader200)-1,nullptr,nullptr,nullptr,"main","cs_5_1",
                       D3DCOMPILE_ENABLE_STRICTNESS,0,&code,nullptr)))return 14;
 Dx12ResizePipeline pipeline;
 if(!pipeline.start(dev.device(),code->GetBufferPointer(),code->GetBufferSize()))return 15;
 Dx12ResizeSession session;
 Frame pixels;
 for(size_t k=0;k<src.size();++k){
  Frame reference;
  if(!upscale::resize_bilinear_rgba(src[k],w,h,dw,dh,reference))return 16;
  for(unsigned j=0;j<4;++j){
   bool reused=false;
   double us=0;
   auto begin=std::chrono::steady_clock::now();
   bool reuse=k!=0||j!=0;
   if(!session.run(dev,pipeline,src[k],w,h,dw,dh,pixels,&us,nullptr,&reused,reuse))return 17;
   double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
   if(reused!=reuse||pixels.size()!=reference.size()||!dev.active())return 18;
   r.reused+=reused;
   for(size_t q=0;q<pixels.size();++q){
    unsigned diff=std::abs(int(pixels[q])-int(reference[q]));
    if(diff>1)return 19;
    r.error[k]=std::max(r.error[k],diff);
   }
   if(j&&!r.frames.add(k*4+j,ms,us/1000.0))return 20;
  }
  out[k]=pixels;
 }
 return dev.active()?0:21;
}
#endif

int main(int argc,char** argv)try{
 if(argc!=3||!argv[2][0]||argv[2][1]||argv[2][0]<'1'||argv[2][0]>'8')return 2;
 const std::string request=argv[1];
 if(request!="cpu"&&request!="radeon")return 3;
#ifdef _WIN32
 if(_setmode(_fileno(stdin),_O_BINARY)==-1||_setmode(_fileno(stdout),_O_BINARY)==-1)return 4;
#endif
 size_t n=argv[2][0]-'0';
 std::vector<Frame> src(n,Frame(bytes)),out(n);
 for(auto &frame:src)if(!std::cin.read(reinterpret_cast<char*>(frame.data()),bytes))return 5;
 if(std::cin.peek()!=std::char_traits<char>::eof())return 6;
 Report r;
 if(request=="radeon"){
#ifdef _WIN32
  if(int rc=gpu(src,out,r))return rc;
#else
  return 11;
#endif
 }else for(size_t i=0;i<n;++i)
  if(!mtb::upscale::resize_bilinear_rgba(src[i],w,h,dw,dh,out[i]))return 7;
 std::cout<<"{\"backend\":\""<<request<<"\",\"vendor\":"<<r.vendor<<",\"device\":"<<r.id
          <<",\"driver\":"<<r.driver<<",\"budget\":"<<r.budget<<",\"allocation\":"<<r.allocation
          <<",\"reused\":"<<r.reused<<",\"samples\":"<<r.frames.size()<<",\"gpu_ms\":[";
 for(unsigned q:{50u,95u,99u})std::cout<<(q==50?"":",")<<r.frames.percentile(q,true);
 std::cout<<"],\"wall_ms\":[";
 for(unsigned q:{50u,95u,99u})std::cout<<(q==50?"":",")<<r.frames.percentile(q,false);
 std::cout<<"],\"delta\":[";
 for(size_t i=0;i<n;++i)std::cout<<(i?",":"")<<r.error[i];
 std::cout<<"]}\n";
 for(auto& frame:out)std::cout.write(reinterpret_cast<const char*>(frame.data()),frame.size());
 std::cout.flush();
 return std::cout?0:8;
}catch(...){return 9;}
