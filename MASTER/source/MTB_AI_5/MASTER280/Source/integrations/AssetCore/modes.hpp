#pragma once
// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#include "core.hpp"
#include "../../WindowsNext/Source/Core/intelligence/mtb_creative_export.hpp"
#include <string_view>

namespace mtb::asset_core::modes {
namespace c = mtb::ai::creative;
namespace prompt = c::prompt_v1;
inline constexpr auto family=prompt::Family::Asset;
enum class Device { CPU, GPU, NPU };
enum class Route { Native, LocalCPU, LocalGPU, LocalNPU, Online };
enum class Reason { None, Policy, DeviceUnavailable, DeviceRejected, OnlineDenied, ProviderFailure, ModelRejected };
struct Request {
    std::string prompt;
    Id seed=0;
    Mode mode=Mode::Hybrid;
    Device device=Device::CPU;
};
struct Report {
    Mode requested=Mode::Native;
    Route controls=Route::Native;
    Reason fallback=Reason::None;
    c::Evidence prompt{}, mesh{}, material{};
};
struct Product {
    Budget::Lease lease;
    Report report;
    prompt::Result result;
    Product(std::shared_ptr<Budget> budget,Id bytes):lease(std::move(budget),bytes){}
    const prompt::AssetPreview& asset()const{return std::get<prompt::AssetPreview>(result.product);}
};
using Output=std::shared_ptr<const Product>;

// Online providers propose three controls only. No prompt, project paths, bank,
// history, or geometry are exposed. Prices are integer minor currency units.
struct Quote {
    std::string provider,currency;
    Id price=0;
    c::Input controls{};
    bool operator==(const Quote&)const=default;
};
struct Remote {
    std::string provider,currency;
    Id price=0;
    bool allowed=false;
    std::function<bool(const Quote&)> approve;
    std::function<c::Input(const Quote&)> predict;
};
struct Services {
    std::shared_ptr<Budget> budget;
    c::dispatch::Backend gpu=nullptr,npu=nullptr;
    Remote remote;
};
inline constexpr Id reservation=16ull<<20;
inline bool valid_controls(const c::Input& values,const c::Input& exact){
    for(size_t i=0;i<3;i++)
        if(!c::valid(values[i])||std::abs(values[i]-exact[i])>.001)return false;
    return true;
}
// Caller owns the existing runtime. Never bind, train, import or save a bank here.
inline c::Input local(const c::Runtime& runtime,const prompt::Recipe& plan,Device device,
                      const Services& host,Report& report,std::stop_token token){
    const auto bank=runtime.specialist_runtime().snapshot();
    const auto x=c::basis(plan.input);
    constexpr unsigned first=3*unsigned(family);
    if(device!=Device::CPU){
        auto backend=device==Device::GPU?host.gpu:host.npu;
        report.fallback=Reason::DeviceUnavailable;
        if(backend){
            MtbSpecialistInput in{};in.rows=3;in.terms=unsigned(x.size());
            std::copy(x.begin(),x.end(),in.features);
            for(unsigned i=0;i<3;i++){
                in.scale[i]=bank.prompt_s[first+i];
                auto& row=bank.prompt_q[first+i];
                std::copy(row.begin(),row.end(),in.weights[i]);
            }
            MtbSpecialistOutput out{};
            bool ok=false;active(token);
            try{ok=backend(in,out);}catch(...){ok=false;}
            active(token);
            c::Input v{out.values[0],out.values[1],out.values[2]};
            if(ok&&valid_controls(v,plan.control.values)){
                report.controls=device==Device::GPU?Route::LocalGPU:Route::LocalNPU;
                return v;
            }
            report.fallback=Reason::DeviceRejected;
        }
    }
    report.controls=Route::LocalCPU;
    return c::dispatch::rows<3>(x,bank.prompt_s,bank.prompt_q,first,false);
}
inline std::optional<c::Input> online(const Remote& api,const c::Input& x,Report& report,
                                      std::stop_token token){
    report.fallback=Reason::OnlineDenied;
    if(!api.allowed||api.provider.empty()||api.provider.size()>80||!api.predict||
       (api.price&&(api.currency.size()!=3||!api.approve)))return {};
    const Quote quote{api.provider,api.currency,api.price,x};
    try{
        if(api.price&&!api.approve(quote))return {};
        active(token);
        report.fallback=Reason::ProviderFailure;
        auto v=api.predict(quote);
        report.controls=Route::Online;report.fallback=Reason::None;
        return v;
    }catch(...){active(token);return {};}
}
inline void inspect_product(const prompt::AssetPreview& a,bool single=false){
    require(a.geometry.ok&&a.material.ok,"generation");
    size_t prior=std::numeric_limits<size_t>::max();
    if(single)require(a.geometry.lod[1].indices.empty()&&a.geometry.lod[2].indices.empty(),"unexpected LOD");
    for(unsigned i=0;i<(single?1u:3u);i++){
        auto& l=a.geometry.lod[i];
        require(l.indices.size()<prior&&!l.indices.empty()&&l.indices.size()%3==0&&
                l.vertices.size()==l.normals.size()&&l.corner_uv.size()==l.indices.size(),"LOD layout");
        prior=l.indices.size();
        for(auto i:l.indices)require(i<l.vertices.size(),"mesh index");
        for(auto& p:l.vertices)for(auto v:p)require(std::isfinite(v),"position");
        for(auto& n:l.normals)require(std::abs(std::hypot(n[0],n[1],n[2])-1)<.001,"normal");
        for(auto& uv:l.corner_uv)for(auto v:uv)require(std::isfinite(v),"uv");
    }
    const auto& m=a.material;
    require(m.width>=32&&m.width<=144&&m.width==m.height,"material size");
    const auto n=m.width*m.height;
    auto validate_map=[](const auto& v,size_t size){
        require(v.size()==size&&std::all_of(v.begin(),v.end(),c::valid),"material channel");
    };
    validate_map(m.base_color,3*n);validate_map(m.roughness,n);validate_map(m.metallic,n);
    validate_map(m.occlusion,n);validate_map(m.height_map,n);
    require(m.normal.size()==3*n,"normal map");
    for(size_t i=0;i<3*n;i+=3)
        require(std::abs(std::hypot(m.normal[i],m.normal[i+1],m.normal[i+2])-1)<.001,"normal map value");
}
struct InputHooks {
    std::function<c::Mesh(const prompt::Recipe&, c::Mode)> build;
    std::function<void(prompt::AssetPreview&)> edit;
    bool single=false;
    Id extra=0;
};
inline bool select_controls(const c::Runtime* runtime,const sm::AiPolicy& policy,const Services& host,
             const Request& request,Report& report,prompt::Recipe& plan,std::stop_token token){
    active(token);
    require(request.mode==Mode::AI||request.mode==Mode::Native||request.mode==Mode::Hybrid,"unknown mode");
    require(request.device==Device::CPU||request.device==Device::GPU||request.device==Device::NPU,"unknown device");
    report.requested=request.mode;
    const auto exact=plan.control.values;
    bool local_student=false;
    if(request.mode!=Mode::Native){
        std::optional<c::Input> v;
        if(policy.enabled()&&policy.provider()==sm::AiProvider::Local)
        {
            if(runtime)v=local(*runtime,plan,request.device,host,report,token);
            else report.fallback=Reason::ProviderFailure;
        }
        else if(policy.enabled()&&policy.provider()==sm::AiProvider::Remote&&policy.online_enabled())
            v=online(host.remote,plan.input,report,token);
        else report.fallback=Reason::Policy;
        active(token);
        if(v&&valid_controls(*v,exact)){
            auto& e=plan.control.evidence;e={};
            for(unsigned i=0;i<3;i++){
                plan.control.values[i]=request.mode==Mode::Hybrid?c::reconcile_control((*v)[i],exact[i],true):(*v)[i];
                e.max_accepted_error=std::max(e.max_accepted_error,std::abs(plan.control.values[i]-exact[i]));
                ++e.student_samples;
            }
            local_student=report.controls!=Route::Online;
        }else{
            require(request.mode==Mode::Hybrid,"AI generation unavailable or rejected");
            if(v)report.fallback=Reason::ModelRejected;
            report.controls=Route::Native;
        }
    }
    active(token);
    report.prompt=plan.control.evidence;
    return local_student;
}
inline Output run_selected(const c::Runtime* runtime,const sm::AiPolicy& policy,const Services& host,
                  const Request& request,std::stop_token token={},const InputHooks& hooks={}){
    active(token);
    require(request.mode==Mode::AI||request.mode==Mode::Native||request.mode==Mode::Hybrid,"unknown mode");
    require(request.device==Device::CPU||request.device==Device::GPU||request.device==Device::NPU,"unknown device");
    auto plan=prompt::recipe(family,request.prompt,c::Mode::Native);
    require(plan.ok,"invalid asset prompt");
    require(hooks.extra<=(256ull<<20),"extra budget");
    auto out=std::make_shared<Product>(host.budget,reservation+hooks.extra);
    auto& report=out->report;
    bool local_student=select_controls(runtime,policy,host,request,report,plan,token);
    auto mode=local_student?c::Mode::VerifiedStudent:c::Mode::Native;
    std::optional<c::Mesh> geometry;
    if(hooks.build){
        geometry.emplace(hooks.build(plan,mode));
        require(geometry->ok,"input geometry");
    }
    active(token);
    auto* supplied=geometry?&*geometry:nullptr;
    // Native evaluation never reads fitted coefficients.
    out->result=local_student?prompt::generate_asset(runtime->snapshot(),plan,request.seed,mode,supplied)
                             :prompt::generate_asset(c::creative_weights,plan,request.seed,mode,supplied);
    active(token);
    require(out->result.ok,"asset generation failed");
    if(hooks.edit)hooks.edit(std::get<prompt::AssetPreview>(out->result.product));
    active(token);
    auto& a=out->asset();inspect_product(a,hooks.single);
    report.prompt=plan.control.evidence;
    report.mesh=a.geometry.evidence;report.material=a.material.evidence;
    if(local_student&&request.mode==Mode::AI)
        require((supplied||report.mesh.student_samples)&&report.material.student_samples,"no learned asset samples");
    return out;
}
inline Output run(const c::Runtime& runtime,const sm::AiPolicy& policy,const Services& host,
                  const Request& request,std::stop_token token={}){
    return run_selected(&runtime,policy,host,request,token);
}
// The engine accessor may bind a weight profile. Resolve it only for local
// model work. Keep native and remote execution independent of local stores.
template<class Engine> const c::Runtime* selected_runtime(Engine& engine,const Request& req,std::stop_token token={}){
    auto& session=engine.project();
    require(session.open(),"closed project");
    active(token);
    const c::Runtime* runtime=nullptr;
    if((req.mode==Mode::AI||req.mode==Mode::Hybrid)&&session.ai().enabled()&&
        session.ai().provider()==sm::AiProvider::Local){
        try{runtime=&engine.ai_runtime().mtb_creative();}
        catch(const std::invalid_argument&){if(req.mode==Mode::AI)throw;}
    }
    return runtime;
}
template<class Engine> Output from_engine(Engine& engine,const Services& host,const Request& req,
                                         std::stop_token token={}){
    auto* runtime=selected_runtime(engine,req,token);
    auto& session=engine.project();
    return run_selected(runtime,session.ai(),host,req,token);
}
} // namespace mtb::asset_core::modes
