#pragma once
#include "hm_aml_compat.hpp"
#include "dx12_fence.hpp"
#include "dx12_dispatch_clock.hpp"
#include "frame_history.hpp"
#include "preview_pacing.hpp"
#include <chrono>
#include <functional>
#include <dxgi1_4.h>
#include <array>
#ifdef MTB_HM_AML_V10_RUNTIME
#include "live_hdr_output.hpp"
#endif
namespace mtb {
class Dx12Viewport {
 Microsoft::WRL::ComPtr<IDXGISwapChain3> chain_;
 std::array<Microsoft::WRL::ComPtr<ID3D12Resource>,2> buffers_;
 Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv_;
 Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator_;
 Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list_;
 Dx12Fence fence_;
 DispatchClock timer_;
 bool timing_=false;
 double gpu_ms_=-1;
 FrameStages stages_{};
 UINT stride_=0;
 bool failed_=false,late_=false;
 UINT64 revision_=0,presents_=0;
 bool begin_commands(Dx12Device& device){
  if(!frame_ready()||!device.active()||!fence_.owns(device))return false;
  // Keep the allocator and all frame resources unavailable until a
  // rejected list is closed or a submitted list has reached its fence.
  failed_=true;
  return SUCCEEDED(allocator_->Reset())&&SUCCEEDED(list_->Reset(allocator_.Get(),nullptr));
 }
 bool execute_commands(Dx12Device& device){
  if(FAILED(list_->Close()))return false;
  ID3D12CommandList* lists[]={list_.Get()};
  device.queue()->ExecuteCommandLists(1,lists);
  return true;
 }
 bool visible_=false;
 UINT flags_=0;
 HANDLE latency_=nullptr;
 PreviewPacing pacing_;
 // A signalled handle is consumed once, even if the current image is
 // retained, a texture is uploaded or a recorder declines submission.
 PreviewPacing::Poll poll_latency()const{
#ifdef MTB_DX12_TEST_STATUS
  const auto simulated=MTB_DX12_TEST_STATUS(FrameLatency);
  if(simulated==S_FALSE)return PreviewPacing::Poll::Busy;
  if(FAILED(simulated))return PreviewPacing::Poll::Failed;
#endif
  switch(WaitForSingleObject(latency_,0)){
   case WAIT_OBJECT_0:return PreviewPacing::Poll::Ready;
   case WAIT_TIMEOUT:return PreviewPacing::Poll::Busy;
   default:return PreviewPacing::Poll::Failed;
  }
 }
public:
 ~Dx12Viewport(){if(latency_)CloseHandle(latency_);}
 const PreviewPacing& pacing()const{return pacing_;}
 HANDLE pending_flip()const{return pacing_.waiting()?latency_:nullptr;}
 void cancel_tick(){pacing_.cancel();}
 bool admit_tick(const Dx12Device& d){
  if(!frame_ready()||!d.active()){cancel_tick();return true;}
  return pacing_.admit(pacing_.needs_signal()?poll_latency():PreviewPacing::Poll::Ready);
 }
 // MsgWaitForMultipleObjectsEx already consumed the signal. Reserve the
 // permit for the resumed tick, without polling the same handle again.
 void resume_tick(bool signalled){
  if(pacing_.waiting())pacing_.admit(signalled?PreviewPacing::Poll::Ready:PreviewPacing::Poll::Failed);
 }
 void invalidate(){visible_=false;gpu_ms_=-1;stages_={};++revision_;}
 UINT64 presented_revision()const{return visible_&&frame_ready()?revision_:0;}
 bool start(Dx12Device& d,HWND hwnd,UINT width,UINT height,bool paced=false){
  if(chain_||!d.active()||!hwnd||!width||!height)return false;
  Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
  if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()))))return false;
  DXGI_SWAP_CHAIN_DESC1 desc{};desc.Width=width;desc.Height=height;desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.BufferCount=2;desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
  Microsoft::WRL::ComPtr<IDXGISwapChain1> chain;
  desc.Flags=paced?DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT:0;
  auto create=[&]{return factory->CreateSwapChainForHwnd(d.queue(),hwnd,&desc,nullptr,nullptr,chain.ReleaseAndGetAddressOf());};
  if(FAILED(create())){
   if(!paced||!d.active())return false;
   desc.Flags=0;
   if(FAILED(create()))return false;
  }
  if(FAILED(chain.As(&chain_)))return false;
  for(UINT i=0;i<2;++i)if(FAILED(chain_->GetBuffer(i,IID_PPV_ARGS(buffers_[i].GetAddressOf())))){release();return false;}
  D3D12_DESCRIPTOR_HEAP_DESC heap{};heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;heap.NumDescriptors=2;
  if(FAILED(d.device()->CreateDescriptorHeap(&heap,IID_PPV_ARGS(rtv_.GetAddressOf())))||
     FAILED(d.device()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(allocator_.GetAddressOf())))||
     FAILED(d.device()->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator_.Get(),nullptr,IID_PPV_ARGS(list_.GetAddressOf())))||
     FAILED(list_->Close())||!fence_.start(d)){release();return false;}
  stride_=d.device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  auto handle=rtv_->GetCPUDescriptorHandleForHeapStart();
  for(auto& b:buffers_){d.device()->CreateRenderTargetView(b.Get(),nullptr,handle);handle.ptr+=stride_;}
  flags_=desc.Flags;
  if(flags_&&SUCCEEDED(chain_->SetMaximumFrameLatency(1))){
   latency_=chain_->GetFrameLatencyWaitableObject();
   if(latency_==INVALID_HANDLE_VALUE)latency_=nullptr;
  }
  pacing_.reset(latency_!=nullptr);
  if(latency_){
   // A new swap chain normally starts with a permit for its initial clear.
   // Otherwise leave the timer on the ordinary synchronized path.
   const auto first=poll_latency();
   pacing_.admit(first==PreviewPacing::Poll::Ready?first:PreviewPacing::Poll::Failed);
  }
  timing_=timer_.start(d);
  if(!timing_)timer_=DispatchClock{};
  gpu_ms_=-1;failed_=false;presents_=0;return true;
 }
 using FrameRecorder=std::function<bool(ID3D12GraphicsCommandList*)>;
#ifdef MTB_HM_AML_V10_RUNTIME
 UINT64 live_signal()const{return fence_.confirmed();}
 UINT64 live_completed()const{return fence_.completed();}
 // Only the dedicated MTBX Live swap chain calls this between frames.
 bool live_hdr()const{return buffers_[0]&&buffers_[0]->GetDesc().Format==live::pq_format;}
 bool select_live_output(Dx12Device& d,bool request){
  if(!frame_ready()||!d.active())return false;
  const bool want=request&&live::hdr_output(chain_.Get());
  if(want==live_hdr())return true;
  const auto desc=buffers_[0]->GetDesc();
  if(!fence_.wait_idle(d))return false;
  invalidate();
  for(auto& b:buffers_)b.Reset();
  auto change=[&](bool hdr){
   return SUCCEEDED(chain_->ResizeBuffers(2,UINT(desc.Width),desc.Height,
        hdr?live::pq_format:live::sdr_format,flags_))&&live::set_space(chain_.Get(),hdr);
  };
  // Never feed PQ pixels to an SDR output after a refused color-space change.
  if(!(want&&change(true))&&!change(false)){failed_=true;return false;}
  auto rtv=rtv_->GetCPUDescriptorHandleForHeapStart();
  for(UINT i=0;i<2;++i){
   if(FAILED(chain_->GetBuffer(i,IID_PPV_ARGS(&buffers_[i])))){failed_=true;return false;}
   d.device()->CreateRenderTargetView(buffers_[i].Get(),nullptr,rtv);
   rtv.ptr+=stride_;
  }
  return true;
 }
 // Live preview. The caller owns the mapped RGBA8 or RGB10A2 upload buffer through fence completion.
 bool present_live(Dx12Device& device, ID3D12Resource* src, UINT width, UINT height, UINT pitch){
  if(!frame_ready()||!src||!width||!height||width>16384||height>16384||
     pitch<width*4||pitch%256||src->GetDesc().Dimension!=D3D12_RESOURCE_DIMENSION_BUFFER||
     src->GetDesc().Width<UINT64(pitch)*height)return false;
  auto* dst=buffers_[chain_->GetCurrentBackBufferIndex()].Get();
  const auto desc=dst->GetDesc();
  if(desc.Width!=width||desc.Height!=height||(desc.Format!=live::sdr_format&&desc.Format!=live::pq_format))return false;
  // The validated full-surface copy overwrites every pixel.
  if(!begin_commands(device))return false;
  gpu_ms_=-1;stages_={};
  auto* commands=list_.Get();
   D3D12_TEXTURE_COPY_LOCATION from{},to{};
   from.pResource=src;from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
   from.PlacedFootprint.Footprint={desc.Format,width,height,1,pitch};
   to.pResource=dst;to.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
   D3D12_RESOURCE_BARRIER barrier{};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
   barrier.Transition={dst,0,D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_COPY_DEST};
   commands->ResourceBarrier(1,&barrier);
   commands->CopyTextureRegion(&to,0,0,0,&from,nullptr);
   std::swap(barrier.Transition.StateAfter,barrier.Transition.StateBefore);
   commands->ResourceBarrier(1,&barrier);
  return finish_present(device,false);
 }
#endif
 // Texture uploads use the same queue and completion rules as draws.
 // They do not clear a back buffer, present, or generate a frame sample.
 bool submit_upload(Dx12Device& d,const FrameRecorder& record){
  if(!record||!begin_commands(d))return false;
  if(!record(list_.Get())){failed_=FAILED(list_->Close());return false;}
  if(!execute_commands(d))return false;
  if(!fence_.wait_idle(d)){late_=fence_.pending();return false;}
  failed_=false;
  invalidate();
  return true;
 }
 bool clear_frame(Dx12Device& d,bool monitor=true,const FrameRecorder& record={}){
  if(!begin_commands(d))return false;
  gpu_ms_=-1;stages_={};
  if(monitor&&timing_)timer_.begin(list_.Get());
  const UINT i=chain_->GetCurrentBackBufferIndex();
  D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition.pResource=buffers_[i].Get();b.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;b.Transition.StateBefore=D3D12_RESOURCE_STATE_PRESENT;b.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;
  list_->ResourceBarrier(1,&b);
  auto h=rtv_->GetCPUDescriptorHandleForHeapStart();h.ptr+=i*stride_;
  const float color[]={0.04f,0.07f,0.12f,1.0f};list_->ClearRenderTargetView(h,color,0,nullptr);
  if(record){
   const auto desc=buffers_[i]->GetDesc();
   D3D12_VIEWPORT viewport{0,0,float(desc.Width),float(desc.Height),0,1};
   D3D12_RECT scissor{0,0,LONG(desc.Width),LONG(desc.Height)};
   list_->OMSetRenderTargets(1,&h,FALSE,nullptr);
   list_->RSSetViewports(1,&viewport);list_->RSSetScissorRects(1,&scissor);
   if(!record(list_.Get())){failed_=FAILED(list_->Close());return false;}
  }
  b.Transition.StateBefore=D3D12_RESOURCE_STATE_RENDER_TARGET;b.Transition.StateAfter=D3D12_RESOURCE_STATE_PRESENT;list_->ResourceBarrier(1,&b);
  return finish_present(d,monitor);
 }
private:
 bool finish_present(Dx12Device& d,bool monitor){
  if(monitor&&timing_)timer_.end(list_.Get());
  if(!execute_commands(d))return false;
  const auto before=revision_;
  using Clock=std::chrono::steady_clock;
  const auto stamp=[monitor]{return monitor?Clock::now():Clock::time_point{};};
  const auto start=stamp();
  // The list already transitioned the back buffer to PRESENT and resolved
  // its timestamps. Mark that work before DXGI queues the synchronized flip.
  // DXGI controls back-buffer availability for the next frame.
  if(!fence_.signal(d))return false;
  const auto signalled=stamp();
  pacing_.submitted();
  const HRESULT hr=present();
  const auto presented=stamp();
  // Even a rejected Present does not cancel the submitted command list.
  const bool idle=fence_.wait_pending(d);
  const auto completed=stamp();
  late_=SUCCEEDED(hr)&&!idle&&fence_.pending();
  failed_=FAILED(hr)||!idle||!d.active();
  visible_=!failed_&&hr==S_OK&&before==revision_;
  if(visible_&&monitor){
   using Ms=std::chrono::duration<double,std::milli>;
   stages_={Ms(presented-signalled).count(),
            Ms(signalled-start).count()+Ms(completed-presented).count()};
  }
  // Only map the resolved query after this submission's fence. A failed
  // map or an invalid interval leaves a gap, never the last good result.
  if(visible_&&monitor&&timing_){
   const auto us=timer_.microseconds();
   if(us>0)gpu_ms_=us/1000.0;
  }
  ++revision_;
  return !failed_;
 }
public:
 bool resize(Dx12Device& d,UINT width,UINT height){
  if(!frame_ready()||!d.active())return false;
  invalidate();
  if(!width||!height)return true;
  const auto current=buffers_[0]?buffers_[0]->GetDesc():D3D12_RESOURCE_DESC{};
  if(current.Width==width&&current.Height==height)return true;
  // Unlike resource reuse, resizing must also drain the later DXGI work.
  if(!fence_.wait_idle(d)){failed_=true;return false;}
  for(auto& buffer:buffers_)buffer.Reset();
  if(FAILED(chain_->ResizeBuffers(2,width,height,DXGI_FORMAT_UNKNOWN,flags_))){failed_=true;return false;}
  for(UINT i=0;i<2;++i){
   if(FAILED(chain_->GetBuffer(i,IID_PPV_ARGS(buffers_[i].GetAddressOf())))){failed_=true;return false;}
  }
  auto handle=rtv_->GetCPUDescriptorHandleForHeapStart();
  for(auto& buffer:buffers_){
   d.device()->CreateRenderTargetView(buffer.Get(),nullptr,handle);
   handle.ptr+=stride_;
  }
  gpu_ms_=-1;failed_=false;return true;
 }
 double consume_delay(){return pacing_.consume_delay();}
 FrameCadence cadence(double completed,double delay)const{
  FrameCadence sample{completed,delay,pacing_.deferrals(),pacing_.coalesced(),pacing_.enabled()};
  if(presented_revision()){
   UINT last=0;
   DXGI_FRAME_STATISTICS stats{};
   if(chain_->GetLastPresentCount(&last)==S_OK)sample.submitted=last;
   // Flip-model statistics may be disjoint, unsupported, or refer to
   // an earlier flip. Export the raw counters, never inferred display FPS.
   if(chain_->GetFrameStatistics(&stats)==S_OK&&stats.PresentCount){
    sample.displayed=stats.PresentCount;
    sample.refresh=stats.PresentRefreshCount;
   }
  }
  return sample;
 }
 double gpu_ms()const{return gpu_ms_;}
 FrameStages stages()const{return presented_revision()?stages_:FrameStages{};}
 bool completion_pending()const{return active()&&late_;}
 // Do not retry a rejected command list, failed Present, failed Signal or
 // removed device. This only consumes a confirmed late queue completion.
 bool recover_completed(const Dx12Device& d){
  if(!completion_pending()||!failed_||!fence_.take_completed(d))return false;
  invalidate();
  failed_=late_=false;
  return true;
 }
 // Drain queued flips before releasing swap-chain buffers. A removed
 // device cannot complete a new fence. Never signal an unrelated queue.
 bool stop(const Dx12Device& d){
  if(active()&&!fence_.owns(d))return false;
  if(active()&&d.active()){
   failed_=true;
   if(fence_.pending()&&!fence_.wait_pending(d))return false;
   if(!fence_.wait_idle(d))return false;
  }
  release();
  return true;
 }
 bool active()const{return chain_.Get()!=nullptr;}
 bool frame_ready()const{return active()&&!failed_;}
 UINT64 present_calls()const{return presents_;}
private:
 void release(){
  pacing_.reset(false);
  if(latency_)CloseHandle(latency_);
  latency_=nullptr;
  flags_=0;
  late_=false;invalidate();timer_=DispatchClock{};timing_=false;fence_.stop();list_.Reset();allocator_.Reset();rtv_.Reset();for(auto& b:buffers_)b.Reset();chain_.Reset();}
 HRESULT present(){
#ifdef MTB_DX12_TEST_STATUS
  if(FAILED(MTB_DX12_TEST_STATUS(FramePresent)))return E_FAIL;
#endif
  ++presents_;
  return chain_->Present(1,0);
 }
};
}
