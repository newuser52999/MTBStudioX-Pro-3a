#pragma once
#include "input_files.hpp"
namespace mtb::asset_core::inputs {
struct Views {Raster front;std::optional<Raster> side;};
struct Existing {m::Output asset;};
struct Obj {std::string text;world::Point origin{};};
struct Edit {
    Triple scale{1,1,1},offset{};
    double yaw=0;
    std::optional<unsigned> tint;
    std::optional<float> roughness,metallic;
    std::optional<Raster> reference;
    float mix=.5f;
};
using Source=std::variant<std::monostate,Views,Obj,Recipe,Existing>;
struct Job {
    m::Request request;
    Source source;
    Edit edit;
};
struct Trace {
    bool front_fit=false,side_fit=false,front_student=false,side_student=false;
    double front_rms=0,side_rms=0;
};
struct Preview {m::Output output;Trace trace;};
// A bounded prompt vocabulary. Unknown terms fail instead of silently creating a default object.
inline std::string canonical(std::string_view text,bool supplied){
    require(!text.empty()&&text.size()<=256,"prompt size");
    std::string s;
    for(unsigned char ch:text){
        if(ch>='A'&&ch<='Z')ch+=32;
        if(space(ch)||ch==','||ch=='.'||ch=='-')s+=' ';
        else {require(ch>='a'&&ch<='z',"prompt character");s+=char(ch);}
    }
    static const std::map<std::string,std::string> alias{
        {"boulder","rock"},{"pebble","rock"},{"cube","block"},{"brick","block"},
        {"turned","lathe"},{"pillar","lathe"},{"wooden","wood"},{"metallic","metal"},
        {"steel","metal"},{"timber","wood"},{"cloth","fabric"},{"granite","stone"},
        {"detailed","high"},{"simple","low"},{"balanced","medium"},{"gentle","soft"},
        {"bold","dramatic"},{"quiet","calm"},{"dynamic","energetic"}
    };
    static const std::array<std::string,5> groups{" low medium high "," soft neutral dramatic ",
        " calm steady energetic "," rock block lathe "," metal wood stone fabric "};
    std::istringstream in(s);std::string word;std::array<std::string,5> fields{};
    while(in>>word){
        if(word=="a"||word=="an"||word=="the"||word=="create"||word=="make"||word=="with"||word=="of")continue;
        if(auto it=alias.find(word);it!=alias.end())word=it->second;
        unsigned k=0;while(k<5&&groups[k].find(" "+word+" ")==std::string::npos)++k;
        require(k<5&&fields[k].empty(),"unknown or conflicting prompt token");
        fields[k]=word;
    }
    require(!fields[4].empty()&&(supplied||!fields[3].empty()),"specify shape and material");
    require(!supplied||fields[3].empty(),"shape conflicts with source geometry");
    if(fields[0].empty())fields[0]="medium";
    if(fields[1].empty())fields[1]="neutral";
    if(fields[2].empty())fields[2]="steady";
    if(supplied)fields[3]="lathe"; // Legacy parser needs a slot; geometry is supplied independently.
    return fields[0]+" "+fields[1]+" "+fields[2]+" "+fields[3]+" "+fields[4];
}
struct Silhouette {
    std::array<double,128> widths{};
    Bytes mask;
    double aspect=1;
};
inline Silhouette measure(const Raster& image){
    raster_ok(image);
    require(image.channels==1&&image.w>=16&&image.h>=16,"silhouette input");
    std::vector<double> widths;unsigned first=image.h,last=0;
    for(unsigned y=0;y<image.h;y++){
        bool on=false;unsigned runs=0;double sum=0,moment=0;
        for(unsigned x=0;x<image.w;x++){
            double v=image.data[y*image.w+x]/255.;
            if(v>.5&&!on)++runs;
            on=v>.5;sum+=v;moment+=v*(x+.5);
        }
        require(runs<=1,"multiple silhouette components");
        if(runs){
            require(std::abs(moment/sum-image.w*.5)<=std::max(1.,image.w*.04),"center silhouette");
            if(first==image.h)first=y;
            last=y;
        }else sum=0;
        widths.push_back(sum);
    }
    require(first<last&&last-first>=15,"empty or short silhouette");
    Silhouette view;
    auto max_width=*std::max_element(widths.begin(),widths.end());
    view.aspect=max_width/(last-first+1);
    require(view.aspect>=.03&&view.aspect<=12,"silhouette aspect");
    for(unsigned y=first;y<=last;y++)require(widths[y]>0,"silhouette gap");
    view.mask.reserve(128*128);
    for(unsigned row=0;row<128;row++){
        double f=first+(last-first)*row/127.;
        auto i=unsigned(f);double w=std::lerp(widths[i],widths[std::min(last,i+1)],f-i);
        view.widths[row]=w/(last-first+1);
        double half=64*.54*w/max_width;
        for(int x=0;x<128;x++){
            const double aa=std::clamp(std::min(x+1.,64.+half)-std::max(double(x),64.-half),0.,1.);
            view.mask.push_back(static_cast<unsigned char>(std::lround(255*aa)));
        }
    }
    return view;
}
inline c::Mesh reconstruct(const Views& views,const c::Runtime* runtime,c::Mode mode,
                           const p::Recipe& plan,Trace& trace,std::stop_token token){
    auto front=measure(views.front);auto side=views.side?measure(*views.side):front;
    auto fit=[&](auto& v){
        if(mode==c::Mode::VerifiedStudent&&runtime){
            auto b=runtime->specialist_runtime().snapshot();
            return shape::fit_mask(v.mask,128,mode,b.shape_s,b.shape_q);
        }
        return shape::fit_mask(v.mask,128,c::Mode::Native);
    };
    auto a=fit(front),b=views.side?fit(side):a;
    trace={a.ok,bool(views.side)&&b.ok,a.student_used,bool(views.side)&&b.student_used,
           a.full_mask_residual,views.side?b.full_mask_residual:0};
    // Rows are the observed projected half-widths. Keep their dimensions.
    // mesh_lod_parametric supplies the angular direction and closes the poles.
    auto radius=[](const Silhouette& s,const shape::Fit& f,double y){
        if(f.ok)return shape::product(shape::basis(y),f.latent)*s.aspect/.54;
        auto pos=std::clamp((1-y)*63.5,0.,127.);
        auto i=unsigned(pos);return std::lerp(s.widths[i],s.widths[std::min(127u,i+1)],pos-i);
    };
    c::Mesh mesh;
    for(unsigned l=0;l<3;l++){
        active(token);
        mesh.lod[l]=c::mesh_lod_parametric(p::rings_for(plan.control.values[2])>>l,
            p::segments_for(plan.control.values[2])>>l,[&](double x,double y,double z)->c::V3{
                double length=std::hypot(x,z);
                if(length<1e-10)return {0,y,0};
                return {x/length*radius(front,a,y),y,z/length*radius(side,b,y)};
            },true,false,false,true);
    }
    mesh.ok=true;return mesh;
}
inline void validate_edit(const Edit& e){
    for(auto x:e.scale)require(x>=.001&&x<=1000,"scale range");
    for(auto x:e.offset)require(std::abs(x)<=10000,"offset range");
    require(std::abs(e.yaw)<=360&&c::valid(e.mix),"rotation or mix");
    if(e.roughness)require(*e.roughness>=.05f&&*e.roughness<=1,"roughness");
    if(e.metallic)require(c::valid(*e.metallic),"metallic");
    if(e.tint)require(*e.tint<=0xffffff,"tint");
    if(e.reference){raster_ok(*e.reference);require(e.reference->channels==3,"RGB reference");}
}
inline float linear(unsigned x){
    double v=(x&255)/255.;return float(v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4));
}
inline void modify(p::AssetPreview& asset,const Edit& e,std::stop_token token){
    auto angle=e.yaw*c::pi/180,cosine=std::cos(angle),sine=std::sin(angle);
    auto rotate=[&](c::V3 v){return c::V3{v[0]*cosine+v[2]*sine,v[1],v[2]*cosine-v[0]*sine};};
    bool transformed=e.scale!=Triple{1,1,1}||e.offset!=Triple{}||e.yaw!=0;
    for(auto& mesh:asset.geometry.lod){
        active(token);
        if(mesh.indices.empty())continue;
        if(transformed){
            for(auto& v:mesh.vertices){
                auto a=wide(v);for(unsigned k=0;k<3;k++)a[k]*=e.scale[k];a=rotate(a);
                for(unsigned k=0;k<3;k++){v[k]=float(a[k]+e.offset[k]);require(std::abs(v[k])<=1e6,"coordinate limit");}
            }
            for(auto& n:mesh.normals){
                auto a=wide(n);for(unsigned k=0;k<3;k++)a[k]/=e.scale[k];n=normalise(rotate(a));
            }
            for(auto& t:mesh.corner_tangent){
                auto v=normalise(rotate({t[0]*e.scale[0],t[1]*e.scale[1],t[2]*e.scale[2]}));
                std::copy(v.begin(),v.end(),t.begin());
            }
        }
        require(mesh.indices.size()%3==0,"triangle count");
        for(size_t i=0;i<mesh.indices.size();i+=3)triangle(mesh,i);
    }
    auto& mat=asset.material;
    for(size_t i=0;i<mat.width*mat.height;i++){
        for(unsigned k=0;k<3;k++){
            auto& color=mat.base_color[i*3+k];
            if(e.reference){
                auto& ref=*e.reference;
                auto x=(i%mat.width)*ref.w/mat.width,y=(i/mat.width)*ref.h/mat.height;
                color=std::lerp(color,linear(ref.data[3*(y*ref.w+x)+k]),e.mix);
            }
            if(e.tint)color*=linear(*e.tint>>(16-8*k));
        }
        if(e.roughness)mat.roughness[i]=*e.roughness;
        if(e.metallic)mat.metallic[i]=*e.metallic;
    }
}
inline Preview generate(const c::Runtime* runtime,const sm::AiPolicy& policy,const m::Services& services,
                        const Job& job,std::stop_token token={}){
    active(token);validate_edit(job.edit);
    require(!policy.enabled()||policy.provider()!=sm::AiProvider::Remote||job.request.mode==Mode::Native,
            "asset input jobs are offline only");
    auto req=job.request;req.prompt=canonical(req.prompt,job.source.index()!=0);
    auto edit=job.edit;Preview result;m::InputHooks hooks;
    if(auto* profile_source=std::get_if<Recipe>(&job.source)){
        validate(*profile_source);
        if(!edit.tint)edit.tint=profile_source->rgb;
        if(!edit.metallic)edit.metallic=profile_source->metal/100.f;
        if(!edit.roughness)edit.roughness=std::max(.05f,profile_source->rough/100.f);
    }
    if(auto* existing=std::get_if<Existing>(&job.source))
        require(existing->asset&&existing->asset->result.ok,"existing preview missing");
    hooks.single=std::holds_alternative<Obj>(job.source)||
        (std::holds_alternative<Existing>(job.source)&&std::get<Existing>(job.source).asset->asset().geometry.lod[1].indices.empty());
    if(job.source.index()){
        hooks.extra=32ull<<20;
        hooks.build=[&](const p::Recipe& plan,c::Mode mode)->c::Mesh{
            if(auto* a=std::get_if<Views>(&job.source))return reconstruct(*a,runtime,mode,plan,result.trace,token);
            if(auto* a=std::get_if<Recipe>(&job.source))return profile(*a,token);
            if(auto* a=std::get_if<Obj>(&job.source))return obj(a->text,token,a->origin);
            auto copy=std::get<Existing>(job.source).asset->asset().geometry;
            copy.evidence={};return copy;
        };
    }
    hooks.edit=[&](p::AssetPreview& asset){modify(asset,edit,token);};
    result.output=m::run_selected(runtime,policy,services,req,token,hooks);
    return result;
}
template<class Engine> Preview from_engine(Engine& engine,const m::Services& host,const Job& job,
                                          std::stop_token token={}){
    auto* runtime=m::selected_runtime(engine,job.request,token);
    auto& session=engine.project();
    return generate(runtime,session.ai(),host,job,token);
}
inline Source load(const fs::path& path){
    auto ext=path_key(path.extension().string());
    require(ext==".obj"||ext==".mtb"||ext==".pgm","unsupported source");
    auto bytes=m::read_piece(path);
    if(ext==".pgm")return Views{netpbm(bytes),{}};
    std::string s(bytes.begin(),bytes.end());
    if(ext==".mtb")return decode(s);
    return Obj{std::move(s)};
}
} // namespace mtb::asset_core::inputs
