#pragma once
// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#include "../../WindowsNext/Source/Core/sim_make_asset_catalog.hpp"
#include "../../WindowsNext/Source/Core/sim_make_ai_policy.hpp"
#include "../../WindowsNext/Source/Core/asset_decode_queue.hpp"
#include "../GeometryProviderRegistry/provider.hpp"
#include "../GeometryProviderRegistry/glb.hpp"
#include <array>
#include <atomic>
#include <bit>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <numbers>
#include <sstream>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <locale>
#include <set>

namespace mtb::asset_core {
namespace sm = mtb::sim_make;
namespace fs = std::filesystem;
using Id = std::uint64_t;
using Bytes = std::vector<unsigned char>;
using Triple = std::array<float,3>;
enum class Mode { Native, AI, Hybrid };
enum class Consumer { Character, Shape, Text3D, Stage, Asset, Video, Movie, Music };
enum class Studio { Game, Asset3D, Animation, Movie, Simulation };
struct Error : std::runtime_error {using runtime_error::runtime_error;};
inline void require(bool value,const char* message) { if(!value) throw Error(message); }
struct Ring { unsigned y_mm, radius_mm; };
struct Recipe {
    // Bottom to top. Positive radii and strictly increasing heights give
    // non-crossing sides and support arbitrary turned props.
    std::vector<Ring> rings{{0,220},{70,220},{100,170},{750,170},{810,205},{850,205}};
    unsigned sides=64;
    unsigned rgb=0x356683, metal=70, rough=32;
    sm::AssetKind kind=sm::AssetKind::Building;
    std::vector<Id> dependencies;
    std::string origin="native", licence="project";
};
inline void validate(const Recipe& r) {
    require(r.rings.size()>=2 && r.rings.size()<=256 && r.rings.front().y_mm==0,"profile");
    unsigned last=0;
    for(size_t i=0;i<r.rings.size();i++){
        auto [y,w]=r.rings[i];
        require((!i||y>last)&&y<=1000000&&w&&w<=100000,"ring bounds");
        last=y;
    }
    require(r.sides>=16 && r.sides<=1024 && r.sides%8==0,"sides");
    require(r.rgb<=0xffffff && r.metal<=100 && r.rough<=100,"PBR");
    require(r.kind==sm::AssetKind::Building||r.kind==sm::AssetKind::Vehicle||
            r.kind==sm::AssetKind::Road||r.kind==sm::AssetKind::Background,"kind");
    require(r.dependencies.size()<=64,"dependencies");
    Id prev=0;
    for(Id id:r.dependencies){require(id>prev,"dependency order or duplicate");prev=id;}
    for(auto s:{std::string_view(r.origin),std::string_view(r.licence)})
        require(!s.empty()&&s.size()<=96&&s.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-")==s.npos,"metadata");
}
inline std::string encode(const Recipe& r) {
    validate(r);
    std::ostringstream o; o.imbue(std::locale::classic());
    o<<"MTBPROP 1 "<<unsigned(r.kind)<<' '<<r.sides<<' '<<r.rgb<<' '<<r.metal<<' '
     <<r.rough<<' '<<r.origin<<' '<<r.licence<<' '<<r.dependencies.size();
    for(auto id:r.dependencies)o<<' '<<id;
    o<<' '<<r.rings.size();
    for(auto [y,w]:r.rings)o<<' '<<y<<' '<<w;
    return o.str()+"\n";
}
inline Recipe decode(const std::string& data) {
    require(data.size()<=16384,"recipe size");
    std::istringstream in(data);in.imbue(std::locale::classic());
    Recipe r;std::string magic;unsigned schema,k,n;
    require(bool(in>>magic>>schema>>k>>r.sides>>r.rgb>>r.metal>>r.rough>>r.origin>>r.licence>>n)
            &&magic=="MTBPROP"&&schema==1&&k<256&&n<=64,"header");
    r.kind=sm::AssetKind(k);r.dependencies.resize(n);
    for(auto& id:r.dependencies)require(bool(in>>id),"dependency");
    require(bool(in>>n)&&n<=256,"ring count");r.rings.resize(n);
    for(auto& p:r.rings)require(bool(in>>p.y_mm>>p.radius_mm),"ring");
    require(encode(r)==data,"noncanonical recipe");
    return r;
}
// Non-cryptographic identity for lookup only. Reuse requires byte equality.
template<class R> inline Id fingerprint(const R& bytes){
    Id v=14695981039346656037ull;
    for(unsigned char c:bytes)v=(v^c)*1099511628211ull;
    return v?v:1;
}
struct Vertex {Triple p,n;float u,v;};
struct Mesh {std::vector<Vertex> vertices;std::vector<unsigned> indices;};
struct Bounds {Triple low,high;};
inline Bounds bounds(const Recipe& r){
    validate(r);unsigned radius=0;
    for(auto a:r.rings) radius=std::max(radius,a.radius_mm);
    float w=radius/1000.f;
    return {{-w,0,-w},{w,r.rings.back().y_mm/1000.f,w}};
}
inline bool overlaps(const Bounds& a,const Bounds& b) {
    for(int i=0;i<3;i++){
        require(std::isfinite(a.low[i])&&std::isfinite(a.high[i])&&a.low[i]<=a.high[i]&&
                std::isfinite(b.low[i])&&std::isfinite(b.high[i])&&b.low[i]<=b.high[i],"bounds");
    }
    for(int i=0;i<3;i++)if(a.high[i]<b.low[i]||b.high[i]<a.low[i])return false;
    return true;
}
inline void active(std::stop_token token){require(!token.stop_requested(),"cancelled");}
inline Mesh revolve(const Recipe& r,unsigned lod,std::stop_token token={}){
    validate(r);require(lod<3,"lod");active(token);
    const unsigned n=r.sides>>lod, count=unsigned(r.rings.size());
    Mesh m;auto& v=m.vertices;auto& f=m.indices;
    v.reserve((n+1)*(count+2)+2);f.reserve(6*n*count);
    for(unsigned j=0;j<count;j++){
        active(token);
        auto lo=r.rings[j?j-1:j],hi=r.rings[std::min(j+1,count-1)],p=r.rings[j];
        double slope=(double(hi.radius_mm)-lo.radius_mm)/(hi.y_mm-lo.y_mm);
        double scale=1/std::hypot(1.,slope);
        for(unsigned i=0;i<=n;i++){
            double a=2*std::numbers::pi*(i%n)/n, x=std::cos(a), z=std::sin(a);
            v.push_back({{float(x*p.radius_mm/1000.),p.y_mm/1000.f,float(z*p.radius_mm/1000.)},
                         {float(x*scale),float(-slope*scale),float(z*scale)},
                         float(i)/n,float(p.y_mm)/r.rings.back().y_mm});
            if(j&&i){
                unsigned b=j*(n+1)+i-1,t=b-(n+1);
                f.insert(f.end(),{t,b,t+1,b,b+1,t+1});
            }
        }
    }
    for(unsigned top:{0u,1u}){
        auto row=top*(count-1)*(n+1),center=unsigned(v.size());
        Triple normal{0,top?1.f:-1.f,0};
        v.push_back({{0,v[row].p[1],0},normal,.5f,.5f});
        for(unsigned i=0;i<=n;i++){
            auto a=v[row+i];v.push_back({a.p,normal,.5f+.5f*a.n[0]/std::hypot(a.n[0],a.n[2]),
                .5f+.5f*a.n[2]/std::hypot(a.n[0],a.n[2])});
            if(i)f.insert(f.end(),{center,center+i+top,center+i+1-top});
        }
    }
    return m;
}
inline void inspect(const Mesh& m,const Recipe& r,unsigned level){
    const auto box=bounds(r);require(level<3,"level");
    unsigned n=r.sides>>level;
    require(m.vertices.size()==(n+1)*(r.rings.size()+2)+2 &&
            m.indices.size()==6*n*r.rings.size(),"mesh size");
    for(auto& v:m.vertices){
        double len=0;
        for(int k=0;k<3;k++){
            require(v.p[k]>=box.low[k]&&v.p[k]<=box.high[k],"position");
            len+=double(v.n[k])*v.n[k];
        }
        require(std::abs(len-1)<1e-5 && v.u>=0&&v.u<=1&&v.v>=0&&v.v<=1,"vertex");
    }
    for(size_t i=0;i<m.indices.size();i+=3){
        auto point=[&](size_t j){
            auto ix=m.indices[i+j];require(ix<m.vertices.size(),"index");return m.vertices[ix].p;
        };
        auto a=point(0),b=point(1),c=point(2);
        for(int k=0;k<3;k++){b[k]-=a[k];c[k]-=a[k];}
        require(b[1]*c[2]!=b[2]*c[1]||b[2]*c[0]!=b[0]*c[2]||b[0]*c[1]!=b[1]*c[0],"triangle");
    }
}
inline void word(Bytes& v,std::uint32_t n){
    for(unsigned i=0;i<32;i+=8)v.push_back(static_cast<unsigned char>(n>>i));
}
inline Bytes finish_glb(std::string json,const Bytes& bin){
    require(json.size()<=(2u<<20)&&bin.size()<=(128u<<20)&&bin.size()%4==0,"GLB dimensions");
    while(json.size()%4)json+=' ';
    Bytes bytes;auto size=std::uint32_t(28+json.size()+bin.size());bytes.reserve(size);
    word(bytes,0x46546c67);word(bytes,2);word(bytes,size);
    word(bytes,std::uint32_t(json.size()));word(bytes,0x4e4f534a);
    bytes.insert(bytes.end(),json.begin(),json.end());
    word(bytes,std::uint32_t(bin.size()));word(bytes,0x004e4942);
    bytes.insert(bytes.end(),bin.begin(),bin.end());
    require(geometry::glb_container_valid(bytes),"invalid GLB");
    return bytes;
}
inline Bytes pack(const Recipe& r,const std::array<Mesh,3>& levels){
    static_assert(sizeof(float)==4&&std::numeric_limits<float>::is_iec559);
    Bytes bin;std::ostringstream j;j.imbue(std::locale::classic());j<<std::setprecision(9);
    auto channel=[](unsigned byte){
        double x=(byte&255)/255.;
        return x<=.04045?x/12.92:std::pow((x+.055)/1.055,2.4);
    };
    auto triple=[&](Triple v){j<<"["<<v[0]<<","<<v[1]<<","<<v[2]<<"]";};
    auto box=bounds(r);
    j<<R"({"asset":{"version":"2.0","generator":"MTBStudioX"},"extras":{"source":")"
     <<r.origin<<R"(","licence":")"<<r.licence<<R"(","collisionMin":)";
    triple(box.low);j<<R"(,"collisionMax":)";triple(box.high);
    j<<R"(},"scene":0,"scenes":[{"nodes":[0]},{"nodes":[1]},{"nodes":[2]}],"nodes":[{"mesh":0},{"mesh":1},{"mesh":2}],"materials":[{"pbrMetallicRoughness":{"baseColorFactor":[)"
     <<channel(r.rgb>>16)<<','<<channel(r.rgb>>8)<<','<<channel(r.rgb)
     <<R"(,1],"metallicFactor":)"<<r.metal/100.<<R"(,"roughnessFactor":)"<<r.rough/100.
     <<R"(}}],"meshes":[)";
    for(unsigned l=0;l<3;l++){
        if(l)j<<',';
        j<<R"({"name":"LOD)"<<l<<R"(","primitives":[{"attributes":{"POSITION":)"<<4*l
         <<R"(,"NORMAL":)"<<4*l+1<<R"(,"TEXCOORD_0":)"<<4*l+2<<R"(},"indices":)"<<4*l+3
         <<R"(,"material":0}]})";
    }
    j<<R"(],"bufferViews":[)";
    auto number=[&](float f){word(bin,std::bit_cast<std::uint32_t>(f));};
    for(unsigned l=0;l<3;l++){
        auto& m=levels[l];inspect(m,r,l);
        if(l)j<<',';
        j<<R"({"buffer":0,"target":34962,"byteStride":32,"byteOffset":)"<<bin.size()
         <<R"(,"byteLength":)"<<32*m.vertices.size()<<"},";
        for(auto& v:m.vertices){
            for(auto x:v.p)number(x);
            for(auto x:v.n)number(x);
            number(v.u);number(v.v);
        }
        j<<R"({"buffer":0,"target":34963,"byteOffset":)"<<bin.size()
         <<R"(,"byteLength":)"<<4*m.indices.size()<<"}";
        for(auto ix:m.indices)word(bin,ix);
    }
    j<<R"(],"accessors":[)";
    for(unsigned l=0;l<3;l++){
        auto& m=levels[l];Triple low=m.vertices[0].p,high=low;
        for(auto& v:m.vertices)for(int k=0;k<3;k++){
            low[k]=std::min(low[k],v.p[k]); high[k]=std::max(high[k],v.p[k]);
        }
        for(unsigned k=0;k<3;k++){
            if(l||k)j<<',';
            j<<R"({"componentType":5126,"bufferView":)"<<2*l<<R"(,"count":)"<<m.vertices.size()
             <<R"(,"byteOffset":)"<<12*k<<R"(,"type":"VEC)"<<(k==2?2:3)<<'"';
            if(!k){j<<R"(,"min":)";triple(low);j<<R"(,"max":)";triple(high);}
            j<<'}';
        }
        j<<R"(,{"componentType":5125,"type":"SCALAR","bufferView":)"<<2*l+1
         <<R"(,"count":)"<<m.indices.size()<<'}';
    }
    j<<R"(],"buffers":[{"byteLength":)"<<bin.size()<<"}]}";
    return finish_glb(j.str(),bin);
}
// Hold the admission reservation until the last preview handle is released.
class Budget {
    std::atomic<Id> free_;
public:
    explicit Budget(Id capacity):free_(capacity){}
    Id available()const{return free_.load();}
    class Lease {
        std::shared_ptr<Budget> pool;Id bytes;
    public:
        Lease(std::shared_ptr<Budget> p,Id n):pool(std::move(p)),bytes(n){
            require(bool(pool),"budget missing");Id a=pool->available();
            do{require(a>=n,"budget exhausted");}while(!pool->free_.compare_exchange_weak(a,a-n));
        }
        Lease(const Lease&)=delete;
        ~Lease(){pool->free_.fetch_add(bytes);}
    };
};
inline Id estimate(const Recipe& r){
    validate(r);
    return 262144ull + 768ull*(r.sides+1)*(r.rings.size()+2);
}
struct Host {
    std::shared_ptr<Budget> pool;
    std::vector<geometry::Adapter> adapters;
    geometry::Request request;
    std::function<Recipe(const Recipe&)> infer;
    std::function<Mesh(const Recipe&,unsigned)> accelerate;
    bool online_approved=false;
};
struct Preview {
private:
    bool used_device_=false;
public:
    Budget::Lease hold;
    const Recipe recipe;
    const std::string source;
    const Id id;
    const Bytes glb;
    const bool assisted,accelerated;
    Preview(std::shared_ptr<Budget> pool,const Recipe& r,const Host& h,bool ai,std::stop_token token)
        :hold(pool,estimate(r)),recipe(r),source(encode(r)),id(fingerprint(source)),
         glb(build(r,h,token)),assisted(ai),accelerated(used_device_) {}
private:

    Bytes build(const Recipe& r,const Host& h,std::stop_token token){
        std::array<Mesh,3> levels;
        if(h.accelerate){
            try{
                for(unsigned l=0;l<3;l++){
                    active(token);levels[l]=h.accelerate(r,l);inspect(levels[l],r,l);
                }
                auto b=pack(r,levels);used_device_=true;return b;
            }catch(const std::exception&){levels={};active(token);}
        }
        for(unsigned l=0;l<3;l++)levels[l]=revolve(r,l,token);
        active(token);return pack(r,levels);
    }
};
using Handle=std::shared_ptr<const Preview>;
inline Handle generate(Recipe r,Mode mode,const Host& h,const sm::AiPolicy& policy,std::stop_token token={}){
    active(token);validate(r);
    require(mode==Mode::Native||mode==Mode::AI||mode==Mode::Hybrid,"mode");
    bool used=false;
    if(mode!=Mode::Native){
        bool eligible=policy.enabled()&&(policy.provider()==sm::AiProvider::Local||
            (policy.provider()==sm::AiProvider::Remote&&policy.online_enabled()&&h.online_approved));
        if(eligible&&h.infer&&geometry::choose(h.adapters,h.request)==geometry::Status::Ready){
            try{
                auto next=h.infer(r);validate(next);
                require(next.dependencies==r.dependencies&&next.kind==r.kind&&next.licence==r.licence,"provider scope");
                r=std::move(next);used=true;
            }catch(const std::exception&){if(mode==Mode::AI)throw;}
        }
        require(used||mode==Mode::Hybrid,"AI unavailable");
    }
    active(token);return std::make_shared<Preview>(h.pool,r,h,used,token);
}
// Project mutations run on the owning editor thread. Workers return only previews.
inline std::string key(const Preview& p){return "MTBProp-"+std::to_string(p.id);}
inline std::string hash(const Preview& p){return "fnv1a64-"+std::to_string(fingerprint(p.glb));}
inline std::string path_key(std::string s){
    for(char& c:s)if(c=='\\')c='/';else if(c>='A'&&c<='Z')c+=32;
    return s;
}
inline void dependencies(const sm::AssetCatalog& assets,const Preview& p){
    for(Id id:p.recipe.dependencies){
        auto* record=assets.find(id);
        require(id!=p.id&&record&&record->state==sm::AssetState::Imported,"missing dependency");
    }
}
template<class Data> inline void verify_file(const fs::path& path,const Data& data){
    require(fs::is_regular_file(fs::symlink_status(path))&&fs::file_size(path)==data.size(),"missing or resized");
    std::ifstream input(path,std::ios::binary);std::array<char,8192> chunk{};
    auto src=reinterpret_cast<const char*>(data.data());
    for(size_t offset=0;offset<data.size();){
        auto n=std::min(chunk.size(),data.size()-offset);
        require(bool(input.read(chunk.data(),n))&&std::equal(chunk.data(),chunk.data()+n,src+offset),"content mismatch");
        offset+=n;
    }
}
inline void verify(const sm::AssetCatalog& assets,const fs::path& root,const Preview& p){
    dependencies(assets,p);
    auto dir=root/key(p);auto a=assets.find(p.id);
    require(a&&a->kind==p.recipe.kind&&a->relative_source==key(p)+"/model.glb"&&
            a->content_hash==hash(p)&&a->state==sm::AssetState::Imported,"catalogue mismatch");
    require(fs::is_directory(fs::symlink_status(dir)),"unsafe folder");
    verify_file(dir/"model.glb",p.glb);verify_file(dir/"recipe.mtb",p.source);
}
inline Handle reopen(const sm::AssetCatalog& assets,const fs::path& root,Id id,const Host& host){
    auto dir=root/("MTBProp-"+std::to_string(id));auto path=dir/"recipe.mtb";
    require(assets.find(id)&&fs::is_directory(fs::symlink_status(dir))&&
        fs::is_regular_file(fs::symlink_status(path))&&fs::file_size(path)<=16384,"missing recipe");
    std::ifstream f(path,std::ios::binary);std::string s(16385,' ');
    f.read(s.data(),s.size());require(f.eof(),"read recipe");s.resize(size_t(f.gcount()));
    auto p=generate(decode(s),Mode::Native,host,{});
    require(p->id==id,"wrong ID");verify(assets,root,*p);return p;
}
template<class Data> inline void write_new(const fs::path& file,const Data& data){
    std::ofstream out;out.exceptions(std::ios::failbit|std::ios::badbit);
    out.open(file,std::ios::binary);out.write(reinterpret_cast<const char*>(data.data()),data.size());
    out.close();verify_file(file,data);
}
enum class Result{ Added,Reused };
template<class Project>
Result accept(Project& project,const fs::path& root,const Preview& p,const std::string& name,
              sm::EngineId expected,std::stop_token token={}){
    active(token);
    require(project.open()&&project.setup().engine==expected&&fs::is_directory(root),"project");
    require(!name.empty()&&name.size()<=128&&std::none_of(name.begin(),name.end(),
        [](unsigned char c){return c<32;}),"logical name");
    auto& db=project.assets();dependencies(db,p);
    auto folder=key(p),relative=folder+"/model.glb";
    if(auto a=db.find(p.id)){
        require(a->engine==expected&&a->logical_name==name,"ID conflict");
        verify(db,root,p);return Result::Reused;
    }
    for(auto& a:db.records()){
        require(path_key(a.relative_source)!=path_key(relative)&&
            (a.engine!=expected||path_key(a.logical_name)!=path_key(name)),"name/path conflict");
    }
    sm::AssetRecord record{p.id,expected,p.recipe.kind,name,relative,hash(p),sm::AssetState::Imported};
    auto dir=root/folder;
    require(fs::create_directory(dir),"folder exists");
    try{
        write_new(dir/"recipe.mtb",p.source);active(token);
        write_new(dir/"model.glb",p.glb);active(token);
        require(project.add_asset(record),"registration refused");
    }catch(...){
        std::error_code ec;
        fs::remove(dir/"recipe.mtb",ec);fs::remove(dir/"model.glb",ec);fs::remove(dir,ec);
        throw;
    }
    return Result::Added;
}
// Read-only consumers share GLB storage. A host must register each real endpoint.
struct Router {
    using Sink=std::function<bool(Consumer,Studio,Handle)>;
    std::array<Sink,8> sinks{};
    bool send(Consumer c,Studio s,Handle p)const{
        unsigned i=unsigned(c);
        if(!p||i>=sinks.size()||unsigned(s)>=5||!sinks[i])return false;
        try{return sinks[i](c,s,std::move(p));}catch(...){return false;}
    }
};
inline bool attach(mtb::stage::PhysicsBridge& bridge,const Preview& p,double x,double floor){
    auto b=bounds(p.recipe);
    return bridge.add_body({p.id,x,floor+b.high[1]/2.,0,0});
}
} // namespace mtb::asset_core
