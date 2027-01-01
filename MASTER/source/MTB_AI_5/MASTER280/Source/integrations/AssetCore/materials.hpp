#pragma once
#include "surface_detail.hpp"
#include <future>

namespace mtb::asset_core::materials {
struct Job {
    Type type=Type::Marble;
    m::Request request{};
    unsigned size=512;
    double wear=.42,strength=1;
    bool mips=false,directx=false;
    in::Edit edit{};
    unsigned workers=1;
};
struct Pixel {
    RGB base{},normal{},orm{};
    std::uint16_t height=0;
    bool operator==(const Pixel&)const=default;
};
struct Level {
    unsigned side;
    mtb::memory::CreativeBuffer<Pixel> texels;
    explicit Level(unsigned n):side(n),texels(size_t(n)*n){}
    const Pixel& at(unsigned x,unsigned y)const{return texels.at(size_t(y)*side+x);}
};
inline Id reservation(const Job& j){
    describe(j.type);require(j.size>=64&&j.size<=4096&&std::has_single_bit(j.size),"size must be 64..4096, power of two");
    require(j.strength>=0&&j.strength<=5&&j.wear>=0&&j.wear<=1,"wear or relief");
    require(j.workers>=1&&j.workers<=8,"worker range");
    in::validate_edit(j.edit);
    require(j.edit.scale==Triple{1,1,1}&&j.edit.offset==Triple{}&&j.edit.yaw==0,"geometry transform on a surface");
    return (16ull<<20)+Id(j.size)*j.size*(j.mips?29:25);
}
struct ResultSet{
    Budget::Lease lease;
    Type type;
    Id seed;
    bool directx;
    m::Report report{};
    std::vector<Level> levels;
    ResultSet(const m::Services& svc,const Job& j):lease(svc.budget,reservation(j)),type(j.type),seed(j.request.seed),directx(j.directx){}
};
using Handle=std::shared_ptr<const ResultSet>;
inline unsigned char quant(double x){
    require(std::isfinite(x),"invalid material sample");
    return static_cast<unsigned char>(sat(x)*255+.5);
}
inline unsigned char display(double x){
    return mtb::ai::generators::formats::display_byte(float(sat(x)),mtb::ai::generators::formats::InputColor::Linear);
}
inline RGB encode_normal(V n){
    auto u=c::normal(n);return {quant(.5+.5*u[0]),quant(.5+.5*u[1]),quant(.5+.5*u[2])};
}
inline V decode_normal(RGB n){return c::normal({2.*n[0]-255,2.*n[1]-255,2.*n[2]-255});}
inline void close_tile(Level& l){
    size_t n=l.side;
    for(size_t y=0;y<n-1;y++)l.texels[y*n+n-1]=l.texels[y*n];
    if(n>1)std::copy_n(l.texels.begin(),n,l.texels.begin()+n*(n-1));
}
template<class F> inline void rows(unsigned n,unsigned workers,std::stop_token token,F fn){
    auto task=[&](unsigned start){for(unsigned y=start;y<n;y+=workers){active(token);fn(y);}};
    std::vector<std::future<void>> running;
    for(unsigned w=1;w<workers;w++)running.emplace_back(std::async(std::launch::async,task,w));
    task(0);for(auto& future:running)future.get();
}
inline Level bake(const Job& job,const c::Material& guide,const m::prompt::Recipe& plan,std::stop_token token){
    auto& label=describe(job.type);unsigned n=job.size,last=n-1;
    auto& edit=job.edit;
    auto tint=rgb(edit.tint.value_or(0xffffff));
    auto& controls=plan.control.values;
    Pattern pattern{label,job.request.seed,n,job.wear,controls[0]};
    Level out(n);
    rows(last,job.workers,token,[&](unsigned y){
        double v=double(y)/last;
        for(unsigned x=0;x<last;x++){
            double u=double(x)/last;auto g=interpolate(guide,u,v);auto field=pattern(u,v,g);
            Pixel& p=out.texels[y*n+x];
            if(edit.reference){
                auto& ref=*edit.reference;
                // Mirrored repeat eliminates the discontinuity of a non-tiling photo.
                auto axis=[](double f,unsigned extent){return unsigned(std::lround((1-std::abs(2*f-1))*(extent-1)));};
                unsigned at=3*(axis(v,ref.h)*ref.w+axis(u,ref.w));
                for(int i=0;i<3;i++)field.color[i]=c::mix(field.color[i],in::linear(ref.data[at+i]),edit.mix);
            }
            for(unsigned i=0;i<3;i++)p.base[i]=display(field.color[i]*tint[i]);
            p.height=std::uint16_t(std::lround(65535*field.z));
            p.orm={quant(.74+.26*g.ao),quant(edit.roughness.value_or(float(field.rough))),quant(edit.metallic.value_or(float(field.metal)))};
        }
    });
    double amplitude=label.relief*job.strength*(.76+.48*controls[2]);
    rows(last,job.workers,token,[&](unsigned row){
        int y=int(row);
        for(int x=0;x<int(last);x++){
            auto height=[&](int i,int j){
                return out.texels[c::wrap(j,last)*n+c::wrap(i,last)].height/65535.;
            };
            double dx=0,dy=0;
            for(int i=-1;i<=1;i++){
                double w=(i?3.:10.)/32;
                dx+=w*(height(x+1,y+i)-height(x-1,y+i));
                dy+=w*(height(x+i,y+1)-height(x+i,y-1));
            }
            auto& p=out.texels[row*n+x];
            p.normal=encode_normal({-dx*amplitude*last,dy*amplitude*last,1});
            double center=height(x,y),shade=0;
            for(int radius:{1,3,9}){
                double valley=.25*(height(x+radius,y)+height(x-radius,y)+height(x,y+radius)+height(x,y-radius))-center;
                shade+=sat(valley*amplitude*last/radius);
            }
            p.orm[0]=quant(p.orm[0]/255.*(1-.24*shade));
        }
    });
    close_tile(out);return out;
}
// Downsample in linear light. Restore unit normals and incorporate normal spread into roughness.
inline Level reduce(const Level& src,std::stop_token token={}){
    require(src.side>1&&std::has_single_bit(src.side),"invalid mip level");
    unsigned n=src.side/2;Level dst(n);
    for(unsigned y=0;y<std::max(1u,n-1);y++){
        active(token);
        for(unsigned x=0;x<std::max(1u,n-1);x++){
            V color{},norm{};double rough=0,metal=0,occ=0,z=0;
            // Integrate the whole footprint, including the final unique sample
            // before the repeated endpoint, with periodic boundaries.
            auto kernel=[&](unsigned k){
                std::array<std::pair<unsigned,double>,5> weights{};
                double span=double(src.side-1)/std::max(1u,n-1);
                double center=span*k,lower=center-span*.5,upper=center+span*.5;
                int start=int(std::floor(lower+.5));
                for(int j=0;j<5;j++){
                    double pos=start+j;
                    weights[j]={c::wrap(start+j,src.side-1),std::max(0.,std::min(upper,pos+.5)-std::max(lower,pos-.5))/span};
                }
                return weights;
            };
            auto xs=kernel(x),ys=kernel(y);
            for(auto [j,wy]:ys)for(auto [i,wx]:xs){
                double weight=wx*wy;if(weight<=0)continue;
                auto& p=src.at(i,j);
                for(unsigned k=0;k<3;k++)color[k]+=weight*in::linear(p.base[k]);
                norm=c::add(norm,c::mul(decode_normal(p.normal),weight));
                rough+=weight*std::pow(p.orm[1]/255.,4);metal+=weight*p.orm[2];occ+=weight*p.orm[0];z+=weight*p.height;
            }
            auto& p=dst.texels[y*n+x];
            for(unsigned k=0;k<3;k++)p.base[k]=display(color[k]);
            p.normal=encode_normal(norm);p.height=std::uint16_t(std::lround(z));
            p.orm={quant(occ/255),quant(c::variance_roughness(std::sqrt(std::sqrt(rough)),norm)),quant(metal/255)};
        }
    }
    close_tile(dst);return dst;
}
inline Handle generate(const c::Runtime* runtime,const sm::AiPolicy& policy,const m::Services& host,const Job& j,std::stop_token token={}){
    active(token);
    require(!policy.enabled()||policy.provider()!=sm::AiProvider::Remote||j.request.mode==Mode::Native,"offline materials only");
    auto out=std::make_shared<ResultSet>(host,j);
    auto& label=describe(j.type);auto req=j.request;
    req.prompt=in::canonical(req.prompt.empty()?label.base:req.prompt,true);
    auto plan=m::prompt::recipe(m::family,req.prompt,c::Mode::Native);
    require(plan.ok,"invalid material prompt");
    bool learned=m::select_controls(runtime,policy,host,req,out->report,plan,token);
    auto make=[&](const c::Bank& b){
        return c::material(b,plan.material,65,65,plan.control.values[1],req.seed,
                learned?c::Mode::VerifiedStudent:c::Mode::Native,true);
    };
    auto guide=learned?make(runtime->snapshot()):make(c::creative_weights);
    require(guide.ok&&(!learned||guide.evidence.student_samples>0),"material inference failed");
    out->report.material=guide.evidence;
    active(token);out->levels.emplace_back(bake(j,guide,plan,token));
    if(j.mips)while(out->levels.back().side>1)out->levels.push_back(reduce(out->levels.back(),token));
    active(token);return out;
}
template<class Engine> Handle from_engine(Engine& engine,const m::Services& host,const Job& job,std::stop_token token={}){
    return generate(m::selected_runtime(engine,job.request,token),engine.project().ai(),host,job,token);
}
enum class Channel {Base,Normal,ORM,Height};
inline Bytes encode_map(const Level& layer,Channel channel,bool dx=false,std::stop_token token={}){
    auto n=layer.side;
    require(n>=1&&n<=4096&&layer.texels.size()==size_t(n)*n&&unsigned(channel)<4,"map layout");
    Bytes raw;bool gray=channel==Channel::Height;raw.reserve(n*(1+n*(gray?2:3)));
    for(unsigned y=0;y<n;y++){
        active(token);raw.push_back(0);
        for(unsigned x=0;x<n;x++){
            auto& p=layer.texels[y*n+x];
            if(gray){raw.push_back(p.height>>8);raw.push_back(p.height&255);continue;}
            auto triplet=channel==Channel::Base?p.base:channel==Channel::Normal?p.normal:p.orm;
            if(channel==Channel::Normal&&dx)triplet[1]=255-triplet[1];
            raw.insert(raw.end(),triplet.begin(),triplet.end());
        }
    }
    auto data=models::png_frame(n,n,gray,raw);active(token);return data;
}
inline models::MapSource maps(Handle item,std::stop_token token={}){
    require(item&&!item->levels.empty()&&item->levels[0].side<=1024,"embedded model needs a material up to 1024");
    return [item,token](unsigned i){
        require(i<3,"GLB channel");
        return encode_map(item->levels[0],Channel(i),false,token);
    };
}
inline std::string metadata(const ResultSet& item){
    auto& d=describe(item.type);
    require(!item.levels.empty(),"empty surface");
    std::ostringstream out;out.imbue(std::locale::classic());
    out<<"MTB_SURFACE 1 "<<item.levels[0].side<<" "<<item.levels.size()<<"\n";
    out<<d.name<<" "<<item.seed<<"\nbase sRGB\nnormal "<<(item.directx?"-Y":"+Y")
       <<"\norm R-occlusion G-roughness B-metallic\nheight unorm16\n";
    return out.str();
}
inline void write(const Handle& h,const fs::path& dest,std::stop_token token={}){
    active(token);require(h&&fs::is_empty(dest),"surface output must be empty");
    write_new(dest/"material.mtb",metadata(*h));
    for(unsigned l=0;l<h->levels.size();l++)for(unsigned k=0;k<4;k++){
        active(token);auto b=encode_map(h->levels[l],Channel(k),h->directx,token);
        write_new(dest/m::surface_path(k,l),b);
    }
    active(token);
}
template<class Session> m::Published publish(Session& project,const fs::path& root,const Handle& item,
       sm::EngineId engine,const std::string& name,std::stop_token token={}){
    require(bool(item),"missing surface");
    return m::transaction(project,root,engine,sm::AssetKind::Image,name,token,"base.png",
                          [&](auto& path){write(item,path,token);});
}
inline Bytes reopen(const sm::AssetCatalog& db,const fs::path& root,Id id,Channel map,unsigned mip=0){
    require(unsigned(map)<4&&mip<=12,"surface channel");
    m::verify_saved(db,root,id);
    auto dir=root/m::directory(id);
    require(fs::is_regular_file(fs::symlink_status(dir/"material.mtb")),"not a material");
    return m::read_piece(dir/m::surface_path(unsigned(map),mip),64u<<20);
}
} // namespace mtb::asset_core::materials
