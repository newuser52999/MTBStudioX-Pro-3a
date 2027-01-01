#pragma once
#include "model_glb.hpp"
namespace mtb::asset_core::models {
struct Job {
    in::Job input;
    std::optional<Form> form;
    std::optional<cat::Type> category;
    MapSource replacement;
    std::optional<uv::Options> atlas;
};
struct Model{
    Budget::Lease lease;
    std::optional<Budget::Lease> atlas_lease;
    std::optional<uv::Levels> layouts;
    m::Output preview;
    ExportInfo stats;
    sm::AssetKind kind=sm::AssetKind::Background;
    Bytes glb;
    in::Trace trace;
    explicit Model(const m::Services& svc):lease(svc.budget,64ull<<20){}
};
using Handle=std::shared_ptr<const Model>;
inline Handle generate(const c::Runtime* runtime,const sm::AiPolicy& policy,const m::Services& host,
                       const Job& job,std::stop_token token={}){
    active(token);
    require(!(job.form&&job.category),"one model source");
    require(!job.input.source.index()||(!job.form&&!job.category),"choose model or external geometry");
    require(!policy.enabled()||policy.provider()!=sm::AiProvider::Remote||job.input.request.mode==Mode::Native,"offline models only");
    auto out=std::make_shared<Model>(host);
    if(job.atlas){
        uv::validate(*job.atlas);
        out->atlas_lease.emplace(host.budget,96ull<<20);
    }
    if(job.form){
        auto form=*job.form;auto& label=describe(form);auto req=job.input.request;
        req.prompt=in::canonical(req.prompt.empty()?label.material:req.prompt,true);
        in::validate_edit(job.input.edit);
        m::InputHooks hooks;hooks.extra=16ull<<20;
        hooks.build=[&](const m::prompt::Recipe& plan,c::Mode){return surface(form,req.seed,plan,token);};
        hooks.edit=[&](m::prompt::AssetPreview& asset){
            cat::palette(asset.material);
            in::modify(asset,job.input.edit,token);
        };
        out->preview=m::run_selected(runtime,policy,host,req,token,hooks);
    }else if(job.category){
        auto& label=cat::describe(*job.category);
        require(label.group!=cat::Group::Production,"use category mode for production resources");
        out->kind=label.kind;
        out->preview=cat::generate(*job.category,runtime,policy,host,job.input,token).output;
    }else{
        auto p=in::generate(runtime,policy,host,job.input,token);out->preview=p.output;out->trace=p.trace;
        if(auto r=std::get_if<Recipe>(&job.input.source))out->kind=r->kind;
    }
    auto& asset=out->preview->asset();
    if(job.atlas){
        auto& levels=out->layouts.emplace();
        double detail=out->preview->result.plan.control.values[2];
        for(unsigned i=0;i<3;i++)if(!asset.geometry.lod[i].indices.empty())
            levels[i]=uv::unwrap(asset.geometry.lod[i],*job.atlas,detail,token);
    }
    out->glb=encode_model(asset,out->stats,token,job.replacement,
                          out->layouts?&*out->layouts:nullptr,job.atlas&&job.atlas->secondary);
    active(token);return out;
}
template<class Engine> Handle from_engine(Engine& engine,const m::Services& host,const Job& job,std::stop_token token={}){
    return generate(m::selected_runtime(engine,job.input.request,token),engine.project().ai(),host,job,token);
}
template<class Session> m::Published publish(Session& project,const fs::path& root,const Handle& item,
        sm::EngineId engine,const std::string& name,std::stop_token token={}){
    require(bool(item),"missing model");
    return m::publish(project,root,item->preview,engine,item->kind,name,token,{},&item->glb);
}
inline Bytes reopen(const sm::AssetCatalog& db,const fs::path& root,Id id){
    m::verify_saved(db,root,id);
    auto bytes=m::read_piece(root/m::directory(id)/"model.glb");
    require(geometry::glb_container_valid(bytes),"invalid model");return bytes;
}
} // namespace mtb::asset_core::models
