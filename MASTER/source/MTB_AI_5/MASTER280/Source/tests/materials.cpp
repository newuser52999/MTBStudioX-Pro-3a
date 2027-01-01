#include "../integrations/AssetCore/materials.hpp"
#include <iostream>
using namespace mtb::asset_core;
namespace mt=mtb::asset_core::materials;
namespace m=mtb::asset_core::modes;
using Type=mt::Type;
using Channel=mt::Channel;
#define CHECK(x) require(bool(x),#x)
template<class F> void bad(F f){try{f();}catch(const Error&){return;}throw Error("unexpected success");}
struct Engine{
    sm::ProjectSetup config;
    sm::AiPolicy policy;
    sm::AssetCatalog db;
    m::c::Runtime rt;
    bool refuse=false,opened=true;unsigned reads=0;
    auto& project(){return *this;}
    auto& ai(){return policy;}
    auto& setup(){return config;}
    auto& assets(){return db;}
    auto& ai_runtime(){return *this;}
    auto& mtb_creative(){++reads;return rt;}
    bool open()const{return opened;}
    bool add_asset(const sm::AssetRecord& a){return !refuse&&db.add(a);}
};
static void validate(const mt::Level& map){
    auto n=map.side;
    CHECK(map.texels.size()==size_t(n)*n);
    for(unsigned i=0;i<n;i++){
        CHECK(map.at(0,i)==map.at(n-1,i)&&map.at(i,0)==map.at(i,n-1));
    }
    for(auto& pixel:map.texels){
        auto& a=pixel.normal;
        CHECK(std::abs(std::hypot(2.*a[0]-255,2.*a[1]-255,2.*a[2]-255)-255)<1.8&&a[2]>=128);
        CHECK(pixel.orm[1]>=12);
    }
}
int main(int argc,char** argv){
    CHECK(argc==2);fs::path root=argv[1];CHECK(fs::is_empty(root));
    Engine app;auto& policy=app.policy;
    CHECK(policy.configure(sm::AiProvider::Local,true,false)&&policy.set_research_enabled(true)&&policy.record_source({"local","80","retained"}));
    auto creative=app.rt.export_checkpoint(),specialist=app.rt.specialist_runtime().export_checkpoint();
    constexpr Id capacity=640ull<<20;
    m::Services host;host.budget=std::make_shared<Budget>(capacity);
    auto make=[](Type type,Mode mode=Mode::Hybrid){
        mt::Job j;j.type=type;j.size=64;j.request.mode=mode;j.request.seed=83;return j;
    };
    auto render=[&](const mt::Job& j){return mt::from_engine(app,host,j);};
    auto samples=root/"surfaces";CHECK(fs::create_directory(samples));
    unsigned total=0;
    auto test=[&](unsigned i,std::string name,auto f){
        CHECK(i==total+1);
        try{f();}catch(const std::exception& ex){std::cerr<<"FAIL V"<<i<<" "<<name<<" "<<ex.what()<<std::endl;throw;}
        CHECK(host.budget->available()==capacity);
        std::cout<<"PASS V"<<++total<<" "<<name<<std::endl;
    };
    std::set<Id> ids;
    for(auto& d:mt::catalog)for(auto mode:{Mode::Native,Mode::AI,Mode::Hybrid}){
        std::string label=mode==Mode::Native?" Native":mode==Mode::AI?" Local AI":" Hybrid";
        test(1+3*unsigned(d.type)+unsigned(mode),d.name+label,[&]{
            auto before=app.reads;
            auto j=make(d.type,mode);
            if(mode==Mode::Hybrid)j.size=256;
            auto h=render(j);auto& r=h->report;
            CHECK(mt::parse(d.name)==d.type&&h->levels.size()==1&&h->type==d.type);
            CHECK(app.reads==before+(mode!=Mode::Native)&&r.requested==mode);
            CHECK(r.controls==(mode==Mode::Native?m::Route::Native:m::Route::LocalCPU));
            CHECK(r.prompt.student_samples==(mode==Mode::Native?0:3)&&!r.mesh.student_samples);
            CHECK((r.material.student_samples>0)==(mode!=Mode::Native));
            auto& level=h->levels[0];validate(level);
            auto [low,high]=std::minmax_element(level.texels.begin(),level.texels.end(),[](auto& a,auto& b){return a.height<b.height;});
            CHECK(high->height>low->height+100);
            if(mode==Mode::Hybrid){
                auto dir=samples/d.name;CHECK(fs::create_directory(dir));mt::write(h,dir);
                CHECK(ids.insert(fingerprint(m::read_piece(dir/"base.png"))).second);
                CHECK(fs::file_size(dir/"height.png")>2*256*256);
                CHECK(!m::manifest(dir).empty());
            }
        });
    }
    auto base=make(Type::Copper);
    test(49,"all surface identities and invalid preset",[&]{
        CHECK(ids.size()==16);bad([]{mt::parse("none");});bad([]{mt::describe(Type::Count);});
    });
    test(50,"repeatable vs new seed",[&]{
        auto a=render(base),b=render(base);CHECK(a->levels[0].texels==b->levels[0].texels);
        auto j=base;j.request.seed++;auto c=render(j);CHECK(a->levels[0].texels!=c->levels[0].texels);
    });
    test(51,"serial and four-worker parity",[&]{auto a=render(base);auto j=base;j.workers=4;CHECK(a->levels[0].texels==render(j)->levels[0].texels);});
    test(52,"concurrent shared read-only banks",[&]{
        auto task=[&]{return mt::generate(&app.rt,policy,host,base);};auto other=std::async(std::launch::async,task);
        auto a=task(),b=other.get();CHECK(a->levels[0].texels==b->levels[0].texels);
    });
    test(53,"complete mip chain and seam closure",[&]{auto j=base;j.size=128;j.mips=true;auto a=render(j);
        CHECK(a->levels.size()==8);unsigned n=128;
        for(auto& l:a->levels){CHECK(l.side==n);validate(l);n/=2;}
        auto path=root/"mips";CHECK(fs::create_directory(path));mt::write(a,path);CHECK(!m::manifest(path).empty());});
    test(54,"linear-light reduction",[&]{
        mt::Level l(4);for(unsigned y=0;y<3;y++)for(unsigned x=0;x<3;x++){
            auto& p=l.texels[y*4+x];p.base.fill(x==0?255:0);p.normal={128,128,255};p.orm={255,100,0};
        }mt::close_tile(l);auto a=mt::reduce(l);auto v=a.at(0,0).base[0];CHECK(v>=155&&v<=157);
    });
    test(55,"normal variance increases filtered roughness",[&]{mt::Level l(4);
        for(unsigned y=0;y<4;y++)for(unsigned x=0;x<4;x++){
            auto& p=l.texels[y*4+x];p.normal=mt::encode_normal({x%2?.8:-.8,0,.6});p.orm={255,32,0};}
        CHECK(mt::reduce(l).at(0,0).orm[1]>80);
    });
    test(56,"DirectX and GL green channel convention",[&]{
        auto j=base;j.directx=true;auto h=render(j);auto& l=h->levels[0];
        auto dir=root/"dx";CHECK(fs::create_directory(dir));mt::write(h,dir);
        auto gl=mt::encode_map(l,Channel::Normal);auto dx=m::read_piece(dir/"normal.png");
        CHECK(gl!=dx&&mt::maps(h)(1)==gl);write_new(root/"gl.png",gl);
    });
    test(57,"zero relief uses flat normals",[&]{auto j=base;j.strength=0;auto h=render(j);
        for(auto& p:h->levels[0].texels)CHECK((p.normal==mt::RGB{128,128,255}));});
    test(58,"wear changes exposed metal coverage",[&]{
        auto amount=[&](double wear){auto j=base;j.wear=wear;unsigned total=0;auto h=render(j);
            for(auto& p:h->levels[0].texels)total+=p.orm[2];return total;};
        CHECK(amount(0)>amount(1));
    });
    test(59,"roughness and metallic override",[&]{auto j=base;j.edit.roughness=.25f;j.edit.metallic=.75f;auto h=render(j);
        for(auto& p:h->levels[0].texels)CHECK(p.orm[1]==64&&p.orm[2]==191);});
    test(60,"reference blend, tint and periodic edges",[&]{
        auto j=base;j.edit.reference=inputs::Raster{2,1,3,{255,255,255,255,255,0}};j.edit.mix=1;j.edit.tint=0xff00ff;
        auto h=render(j);auto& l=h->levels[0];validate(l);CHECK((l.at(0,0).base==mt::RGB{255,0,255}));CHECK(l.at(32,0).base[2]==0);
    });
    test(61,"reject unsupported dimensions",[&]{for(auto n:{0u,32u,127u,4097u,8192u}){auto j=base;j.size=n;bad([&]{render(j);});}});
    test(62,"reject NaN and invalid options",[&]{
        auto j=base;j.wear=std::numeric_limits<double>::quiet_NaN();bad([&]{render(j);});
        j=base;j.workers=9;bad([&]{render(j);});j=base;j.strength=-.1;bad([&]{render(j);});
        j=base;j.request.prompt="rock metal";bad([&]{render(j);});
    });
    test(63,"4K reservation denied before allocation if short",[&]{
        auto j=base;j.size=4096;j.mips=true;auto bytes=mt::reservation(j);CHECK(bytes<capacity);
        auto s=host;s.budget=std::make_shared<Budget>(bytes-1);
        bad([&]{mt::from_engine(app,s,j);});CHECK(s.budget->available()==bytes-1);
    });
    test(64,"closed project and cancellation before profile access",[&]{
        std::stop_source src;src.request_stop();auto before=app.reads;
        bad([&]{mt::from_engine(app,host,base,src.get_token());});
        app.opened=false;bad([&]{render(base);});app.opened=true;CHECK(app.reads==before);
    });
    test(65,"Local AI failure and Hybrid recovery",[&]{
        sm::AiPolicy disabled;auto a=mt::generate(nullptr,disabled,host,base);
        CHECK(a->report.controls==m::Route::Native&&!a->report.material.student_samples);
        bad([&]{mt::generate(nullptr,disabled,host,make(Type::Oak,Mode::AI));});
    });
    test(66,"remote provider never dispatched",[&]{
        sm::AiPolicy rem;CHECK(rem.configure(sm::AiProvider::Remote,true,true));auto s=host;
        unsigned calls=0;s.remote.allowed=true;s.remote.predict=[&](auto&){++calls;return m::c::Input{};};
        bad([&]{mt::generate(nullptr,rem,s,base);});CHECK(calls==0);
    });
    test(67,"GPU and NPU absence recovers to local CPU",[&]{
        for(auto d:{m::Device::GPU,m::Device::NPU}){
            auto j=base;j.request.device=d;auto h=render(j);
            CHECK(h->report.controls==m::Route::LocalCPU&&h->report.fallback==m::Reason::DeviceUnavailable);
        }
    });
    test(68,"attach surface to existing V70 geometry",[&]{
        auto h=render(base);models::Job j;j.form=models::Form::Nut;
        auto a=models::from_engine(app,host,j);j.replacement=mt::maps(h);
        auto b=models::from_engine(app,host,j);
        CHECK(a->glb!=b->glb&&a->stats.triangles==b->stats.triangles&&a->stats.points==b->stats.points);
        write_new(root/"nut.glb",b->glb);
    });
    test(69,"invalid channel and atlas dimension",[&]{
        auto h=render(base);bad([&]{mt::encode_map(h->levels[0],Channel(8));});bad([&]{mt::maps(h)(3);});
        bad([&]{mt::maps({});});
    });
    auto engine=app.config.engine;Id id=0;
    auto save=[&](const mt::Job& j){return mt::publish(app,root,render(j),engine,"Copper");};
    test(70,"V9 image record and four textures",[&]{
        auto a=save(base);id=a.id;CHECK(a.status==Result::Added&&app.db.find(id)->kind==sm::AssetKind::Image);
        CHECK(app.db.find(id)->relative_source==m::directory(id)+"/base.png");
    });
    test(71,"exact duplicate reuses one record",[&]{auto a=save(base);CHECK(a.id==id&&a.status==Result::Reused&&app.db.records().size()==1);});
    test(72,"name conflict retains original",[&]{bad([&]{save(make(Type::Oak));});m::verify_saved(app.db,root,id);});
    test(73,"reopen all channels byte-for-byte",[&]{auto h=render(base);
        for(unsigned i=0;i<4;i++)CHECK(mt::reopen(app.db,root,id,Channel(i))==mt::encode_map(h->levels[0],Channel(i)));
        bad([&]{mt::reopen(app.db,root,id,Channel::Base,1);});});
    test(74,"failed catalogue transaction removes mip files",[&]{
        auto dir=root/"rollback";CHECK(fs::create_directory(dir));auto j=make(Type::Steel);j.mips=true;
        app.refuse=true;bad([&]{mt::publish(app,dir,render(j),engine,"Steel");});app.refuse=false;CHECK(fs::is_empty(dir));
    });
    test(75,"same-size map corruption blocks reuse",[&]{
        auto p=root/m::directory(id)/"orm.png";auto original=m::read_piece(p);
        {std::fstream f(p,std::ios::in|std::ios::out|std::ios::binary);f.seekp(99);f.put(char(original[99]^1));}
        bad([&]{mt::reopen(app.db,root,id,Channel::ORM);});bad([&]{save(base);});
        fs::remove(p);write_new(p,original);
    });
    test(76,"missing sidecar detected",[&]{
        auto f=root/m::directory(id)/"height.png";auto b=m::read_piece(f);fs::remove(f);
        bad([&]{m::verify_saved(app.db,root,id);});write_new(f,b);
    });
    test(77,"unexpected sidecar detected",[&]{
        auto f=root/m::directory(id)/"stray";write_new(f,std::string("file"));bad([&]{m::verify_saved(app.db,root,id);});fs::remove(f);
    });
    test(78,"cancelled publication preserves project",[&]{
        auto h=render(base);std::stop_source s;s.request_stop();bad([&]{mt::publish(app,root,h,engine,"copy",s.get_token());});
        CHECK(!fs::exists(root/".mtb-asset-staging"));
    });
    test(79,"creative and specialist weights unchanged",[&]{
        CHECK(app.rt.export_checkpoint()==creative&&app.rt.specialist_runtime().export_checkpoint()==specialist);
    });
    test(80,"learning retained and final catalogue valid",[&]{
        CHECK(app.db.records().size()==1&&policy.sources().size()==1&&policy.sources().front().title=="retained"&&policy.research_enabled());
        m::verify_saved(app.db,root,id);
    });
    CHECK(total==80);
}
