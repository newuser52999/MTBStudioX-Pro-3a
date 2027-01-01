#pragma once
#include "category_shapes.hpp"

namespace mtb::asset_core::categories {
namespace m=modes;
struct Item {
    Type type;
    Id seed;
    m::Output output;
    Bounds bounds;
    std::optional<c::Sound> sound;
};
inline Bounds measure(const c::Mesh& mesh){
    Bounds b{};
    require(mesh.ok&&!mesh.lod[0].vertices.empty(),"empty geometry");
    b.high=b.low=mesh.lod[0].vertices.front();
    for(auto& level:mesh.lod)for(auto& v:level.vertices)for(int i=0;i<3;i++){
        b.low[i]=std::min(b.low[i],v[i]);b.high[i]=std::max(b.high[i],v[i]);
    }
    return b;
}
inline Item generate(Type t,const c::Runtime* runtime,const sm::AiPolicy& policy,const m::Services& svc,
                     const in::Job& job,std::stop_token token={}){
    active(token);
    auto& spec=describe(t);
    require(job.source.index()==0,"use a preset or import, not both");
    require(!policy.enabled()||policy.provider()!=sm::AiProvider::Remote||job.request.mode==Mode::Native,"offline categories only");
    auto req=job.request;
    req.prompt=in::canonical(req.prompt.empty()?spec.surface:req.prompt,true);
    in::validate_edit(job.edit);
    m::InputHooks hooks;
    hooks.extra=16ull<<20;
    hooks.build=[&](const m::prompt::Recipe& plan,c::Mode){
        return assemble(t,req.seed,plan,token);
    };
    hooks.edit=[&](m::prompt::AssetPreview& a){
        paint(a.material,t);in::modify(a,job.edit,token);
    };
    auto output=m::run_selected(runtime,policy,svc,req,token,hooks);
    Item result{t,req.seed,output,measure(output->asset().geometry),{}};
    if(t==Type::Sound){
        bool learned=output->report.controls!=m::Route::Native;
        const auto mode=learned?c::Mode::VerifiedStudent:c::Mode::Native;
        auto render=[&](const c::Bank& bank){
            return c::sound(bank,c::SoundKind::MetalHit,24000,.48,.7,.5,.1,.05,req.seed,mode);
        };
        result.sound=learned?render(runtime->snapshot()):render(c::creative_weights);
        require(result.sound->ok&&(!learned||result.sound->evidence.student_samples),"effect generation");
    }
    active(token);return result;
}
template<class Engine> Item from_engine(Type t,Engine& engine,const m::Services& svc,const in::Job& job,
                                        std::stop_token token={}){
    return generate(t,m::selected_runtime(engine,job.request,token),engine.project().ai(),svc,job,token);
}
inline stage::InteractiveObject object(const Item& item,Id id){
    require(id!=0,"zero id");auto& b=item.bounds;auto& d=describe(item.type);
    stage::InteractiveObject o;
    o.visual.id=id;o.kind=d.interaction;o.visual.collidable=d.solid;
    o.visual.bounds={b.low[0],b.low[1],b.high[0]-b.low[0],b.high[1]-b.low[1]};
    if(o.kind==O::Hazard)o.damage_per_second=16;
    if(o.kind==O::Platform){
        o.start_x=o.visual.bounds.x;o.start_y=o.visual.bounds.y;
        o.end_x=o.start_x+4;o.end_y=o.start_y;o.speed=1.25;
    }
    return o;
}
inline sprites::Atlas atlas(Type t){
    require(t==Type::Sprite||t==Type::Sheet,"no sprite atlas");
    sprites::Atlas a;auto n=t==Type::Sheet?8u:1u;
    require(sprites::directional_grid_atlas(128,128*n,1,n,125,n,a),"sprite atlas");
    return a;
}
// Orthographic software projection with a depth buffer. No GPU is required.
inline Bytes project_bitmap(const m::Output& output,const Bounds& box,bool texture,unsigned views,unsigned size,
        const std::function<Triple(double,double)>& replacement={},const std::vector<in::UV>* atlas=nullptr){
    require((views==1||views==8)&&size>=32&&size<=512,"bitmap bounds");
    unsigned height=views*size,bytes=4*height*size;
    Bytes b;auto half=[&](unsigned n){b.push_back(n&255);b.push_back((n>>8)&255);};
    half(0x4d42);word(b,122+bytes);word(b,0);word(b,122);
    word(b,108);word(b,size);word(b,height);half(1);half(32);word(b,3);word(b,bytes);
    for(int i=0;i<4;i++)word(b,0);
    word(b,0xff0000);word(b,0xff00);word(b,0xff);word(b,0xff000000);word(b,0x73524742);
    b.resize(122+bytes);
    auto& asset=output->asset();auto& mesh=asset.geometry.lod[0];auto& mat=asset.material;
    if(texture&&views==1){
        for(unsigned y=0;y<size;y++)for(unsigned x=0;x<size;x++){
            auto i=(y*mat.height/size)*mat.width+x*mat.width/size;
            auto pos=122+4*((size-1-y)*size+x);
            for(unsigned k=0;k<3;k++)b[pos+2-k]=mtb::ai::generators::formats::display_byte(
                mat.base_color[3*i+k],mtb::ai::generators::formats::InputColor::Linear);
            b[pos+3]=255;
        }
        return b;
    }
    V center{},extent{};
    for(int i=0;i<3;i++){
        center[i]=(box.high[i]+box.low[i])*.5;
        extent[i]=box.high[i]-box.low[i];
    }
    double scale=.93*size/std::hypot(extent[0],extent[1],extent[2]);
    for(unsigned f=0;f<views;f++){
        double yaw=.58+f*c::pi/4,pitch=.32;
        V u{std::cos(yaw),0,-std::sin(yaw)},w{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
        V v=c::cross(w,u);
        std::vector<double> z(size*size,-1e30);
        std::vector<V> points;
        for(auto& point:mesh.vertices){
            auto d=c::sub(in::wide(point),center);
            points.push_back({size*.5+scale*c::dot(d,u),size*.5-scale*c::dot(d,v),c::dot(d,w)});
        }
        for(size_t i=0;i<mesh.indices.size();i+=3){
            auto a=points[mesh.indices[i]],q=points[mesh.indices[i+1]],r=points[mesh.indices[i+2]];
            double det=(q[0]-a[0])*(r[1]-a[1])-(q[1]-a[1])*(r[0]-a[0]);
            if(std::abs(det)<1.e-10)continue;
            int minx=std::max(0,int(std::min({a[0],q[0],r[0]}))),maxx=std::min(int(size)-1,int(std::max({a[0],q[0],r[0]})));
            int miny=std::max(0,int(std::min({a[1],q[1],r[1]}))),maxy=std::min(int(size)-1,int(std::max({a[1],q[1],r[1]})));
            for(int y=miny;y<=maxy;y++)for(int x=minx;x<=maxx;x++){
                double dx=x+.5-a[0],dy=y+.5-a[1];
                double s=(dx*(r[1]-a[1])-dy*(r[0]-a[0]))/det;
                double t=((q[0]-a[0])*dy-(q[1]-a[1])*dx)/det;
                if(s<0||t<0||s+t>1)continue;
                double depth=a[2]+s*(q[2]-a[2])+t*(r[2]-a[2]);
                if(depth<=z[y*size+x])continue;
                z[y*size+x]=depth;
                double weights[]={1-s-t,s,t},tx=0,ty=0;V normal{};
                for(int k=0;k<3;k++){
                    if(atlas){
                        auto uv=atlas->at(i+k);tx+=weights[k]*uv[0];ty+=weights[k]*(1-uv[1]);
                    }else{
                        tx+=weights[k]*mesh.corner_uv[i+k][0];ty+=weights[k]*mesh.corner_uv[i+k][1];
                    }
                    normal=c::add(normal,c::mul(in::wide(mesh.normals[mesh.indices[i+k]]),weights[k]));
                }
                auto pos=std::min(mat.height-1,size_t((1-std::clamp(ty,0.,1.))*mat.height))*mat.width+
                         std::min(mat.width-1,size_t(std::clamp(tx,0.,1.)*mat.width));
                auto pixel=replacement?replacement(tx,1-ty):
                    Triple{mat.base_color[3*pos],mat.base_color[3*pos+1],mat.base_color[3*pos+2]};
                double lighting=.31+.85*std::max(0.,c::dot(c::normal(normal),{.39,.84,.37}));
                size_t o=122+4*((height-1-f*size-y)*size+x);
                for(int k=0;k<3;k++)b[o+2-k]=static_cast<unsigned char>(std::lround(255*std::pow(
                    std::clamp(pixel[k]*lighting,0.,1.),1./2.2)));
                b[o+3]=255;
            }
        }
    }
    return b;
}
inline Bytes bitmap(const Item& item,unsigned views=1,unsigned size=128){
    return project_bitmap(item.output,item.bounds,item.type==Type::Texture,views,size);
}
inline std::string metadata(const Item& item){
    auto& spec=describe(item.type);auto& b=item.bounds;
    std::ostringstream o;o.imbue(std::locale::classic());o<<std::setprecision(10);
    o<<"MTB_CATEGORY 1\n"<<spec.name<<" "<<unsigned(spec.group)<<" "<<unsigned(spec.kind)<<" "<<item.seed<<"\n";
    o<<"bounds_m";for(auto x:b.low)o<<" "<<x;for(auto x:b.high)o<<" "<<x;
    o<<"\ninteraction "<<unsigned(spec.interaction)<<" solid "<<spec.solid<<"\n";
    if(item.type==Type::Lamp)o<<"point_light lumens 1150 kelvin 3200 range_m 9\n";
    if(item.type==Type::Particles)o<<"emitter rate_hz 35 lifetime_s 1.2 speed_mps 2.2 gravity 3.4\n";
    if(item.type==Type::Camera)o<<"camera fov_deg 48 near_m 0.1 far_m 200 target 0 1 0\n";
    if(item.type==Type::Simulation)o<<"pendulum length_m 1.5 gravity 9.81 damping 0.15\n";
    if(item.type==Type::Sheet||item.type==Type::Sprite){
        auto a=atlas(item.type);
        for(auto& f:a.frames)o<<"frame "<<f.facing<<" "<<f.x<<" "<<f.y<<" "<<f.width<<" "<<f.height<<" "<<f.duration_ms<<"\n";
    }
    return o.str();
}
inline std::string motion(Type type){
    require(describe(type).kind==K::Animation,"not a motion resource");
    std::ostringstream out;out.imbue(std::locale::classic());out<<std::setprecision(12);
    out<<"tick_120hz,x_m,y_m,z_m,yaw_rad,roll_rad\n";
    double angle=.7,omega=0;
    for(unsigned i=0;i<=480;i++){
        double a=2*c::pi*i/480;
        out<<i<<",";
        if(type==Type::Camera)out<<4*std::sin(a)<<",1,"<<4*std::cos(a)<<","<<a+c::pi<<",0";
        else if(type==Type::Animation)out<<"0,0,0,"<<a<<",0";
        else{
            out<<1.5*std::sin(angle)<<","<<2-1.5*std::cos(angle)<<",0,0,"<<angle;
            omega+=(-9.81/1.5*std::sin(angle)-.15*omega)/120.;angle+=omega/120.;
        }
        out<<"\n";
    }
    return out.str();
}
inline void companions(const Item& item,const fs::path& dir){
    auto t=item.type;
    write_new(dir/"category.mtb",metadata(item));
    if(t==Type::Sheet||t==Type::Sprite||t==Type::Texture){
        auto pixels=bitmap(item,t==Type::Sheet?8:1,t==Type::Texture?unsigned(item.output->asset().material.width):128);
        write_new(dir/"sprite.bmp",pixels);
    }
    if(describe(t).kind==K::Animation)write_new(dir/"motion.csv",motion(t));
    if(t==Type::Sound)require(item.sound&&c::export_detail::wav(dir/"effect.wav",*item.sound),"audio export");
}
template<class Session> m::Published publish(Session& session,const fs::path& root,const Item& item,
          sm::EngineId engine,const std::string& name,std::stop_token token={}){
    auto& spec=describe(item.type);
    return m::publish(session,root,item.output,engine,spec.kind,name,token,[&](const fs::path& path){companions(item,path);});
}
} // namespace mtb::asset_core::categories
