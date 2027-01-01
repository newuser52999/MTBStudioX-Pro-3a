#include "../integrations/AssetCore/inputs.hpp"
#include <iostream>
#include <random>
#include <future>
using namespace mtb::asset_core;
namespace in=mtb::asset_core::inputs;
namespace m=mtb::asset_core::modes;
namespace c=m::c;
#define CHECK(x) require(bool(x),#x)
template<class F> void bad(F f){try{f();}catch(const Error&){return;}throw Error("unexpected success");}
static in::Raster mask(int radius,bool noisy=false){
    in::Raster r{128,128,1,Bytes(128*128)};
    for(int y=0;y<128;y++){
        int w=radius+(noisy?(y%5)-2:0);
        for(int x=64-w;x<64+w;x++)r.data[y*128+x]=255;
    }
    return r;
}
static in::Raster ellipse(int radius,bool noisy=false){
    auto r=mask(0);
    for(int y=0;y<128;y++){
        double t=1-(y+.5)/64.;
        int w=std::max(1,int(std::lround(radius*std::sqrt(1-t*t)))+(noisy?(y%5)-2:0));
        for(int x=64-w;x<64+w;x++)r.data[y*128+x]=255;
    }
    return r;
}
static Bytes pixels(const in::Raster& r){
    auto h=std::string(r.channels==1?"P5":"P6")+"\n# source\n"+std::to_string(r.w)+" "+std::to_string(r.h)+"\n255\n";
    Bytes b(h.begin(),h.end());b.insert(b.end(),r.data.begin(),r.data.end());return b;
}
static const std::string plane="v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\n";
static const std::string square=plane+"f 1 2 3 4\n";
int main(int argc,char** argv){
    CHECK(argc==2);fs::path root=argv[1];CHECK(fs::is_empty(root));
    c::Runtime r;const auto creative=r.export_checkpoint(),specialists=r.specialist_runtime().export_checkpoint();
    sm::AiPolicy local,off;CHECK(local.configure(sm::AiProvider::Local,true,false));
    CHECK(local.set_research_enabled(true)&&local.record_source({"input","1","preserved"}));
    m::Services svc;svc.budget=std::make_shared<Budget>(256ull<<20);
    auto render=[&](const in::Job& job){return in::generate(&r,local,svc,job);};
    unsigned passed=0;
    auto test=[&](unsigned n,const char* label,auto fun){
        CHECK(n==passed+1);
        try{fun();}catch(const std::exception& e){std::cerr<<"FAIL V"<<n<<" "<<label<<" "<<e.what()<<std::endl;throw;}
        std::cout<<"PASS V"<<++passed<<" "<<label<<std::endl;
    };
    in::Job text{{"A detailed granite boulder",71,Mode::Hybrid},{},{}};
    in::Job shape{{"simple steel",71,Mode::Hybrid},in::Views{ellipse(32),{}},{}};
    in::Job model{{"wood",71,Mode::AI},in::Obj{square},{}};
    in::Job manual{{"low metal",11,Mode::Hybrid},Recipe{},{}};
    auto rgb=in::Raster{2,1,3,{255,0,0,0,255,0}};
    test(1,"legacy prompt parity",[]{CHECK(in::canonical("high dramatic energetic lathe metal",false)=="high dramatic energetic lathe metal");});
    test(2,"alias and default expansion",[&]{CHECK(in::canonical(text.request.prompt,false)=="high neutral steady rock stone");});
    test(3,"unknown, repeated, conflicting and oversized prompts",[&]{
        for(auto s:{"","stone","rock","metal stone block","low high rock metal","metal block dragon","wood block block"})
            bad([&]{in::canonical(s,false);});
        bad([&]{in::canonical(std::string(300,'A'),false);});
    });
    test(4,"source geometry cannot be silently replaced",[]{bad([]{in::canonical("rock stone",true);});});
    test(5,"text procedural CPU",[&]{auto q=text;q.request.mode=Mode::Native;auto o=in::generate(nullptr,off,svc,q).output;
        CHECK(o->report.controls==m::Route::Native&&o->asset().geometry.lod[0].indices.size()>100);});
    test(6,"text local AI geometry and PBR",[&]{auto q=text;q.request.mode=Mode::AI;auto o=render(q).output;
        CHECK(o->report.mesh.student_samples&&o->report.material.student_samples);});
    test(7,"text Hybrid repeatability",[&]{auto a=render(text).output,b=render(text).output;
        CHECK(a->report.prompt.student_samples==3&&a->asset().geometry.lod[0].vertices==b->asset().geometry.lod[0].vertices);});
    test(8,"binary grayscale import and comments",[]{auto a=mask(32);CHECK(in::netpbm(pixels(a)).data==a.data);});
    test(9,"binary RGB import",[&]{CHECK(in::netpbm(pixels(rgb)).data==rgb.data);});
    test(10,"truncated and oversized raster refusal",[&]{
        auto b=pixels(rgb);for(size_t n=0;n<b.size();n++)bad([&]{in::netpbm(std::span(b).first(n));});
        b.push_back(0);bad([&]{in::netpbm(b);});bad([]{in::raster_ok({99999,2,1,{}});});
    });
    test(11,"single-view reconstruction",[&]{auto p=render(shape);CHECK(p.trace.front_fit&&!p.trace.side_fit);
        auto& l=p.output->asset().geometry.lod[0];CHECK(l.vertices.size()>100&&p.output->report.mesh.student_samples==0);});
    test(12,"independent side profile",[&]{
        auto q=shape;std::get<in::Views>(q.source).side=ellipse(16);
        auto p=render(q);CHECK(p.trace.side_fit);float x=0,z=0;
        for(auto v:p.output->asset().geometry.lod[0].vertices){x=std::max(x,v[0]);z=std::max(z,v[2]);}
        CHECK(std::abs(x-.5)<.01&&std::abs(z-.25)<.01);
    });
    test(13,"noisy silhouette and learned material",[&]{
        auto q=shape;q.source=in::Views{ellipse(36,true),{}};q.request.mode=Mode::AI;
        auto p=render(q);CHECK(p.trace.front_student&&p.output->report.material.student_samples);
        std::cout<<"Shape specialist accepted="<<p.trace.front_student<<" fitted="<<p.trace.front_fit<<" RMS="<<p.trace.front_rms<<std::endl;
    });
    test(14,"measured rows retained outside fit envelope",[&]{
        auto q=shape;auto image=mask(32);
        for(int y=48;y<80;y++)for(int x=0;x<128;x++)if(x<54||x>=74)image.data[y*128+x]=0;
        q.source=in::Views{image,{}};auto p=render(q);CHECK(!p.trace.front_fit&&p.output->asset().geometry.ok);
        for(auto& level:p.output->asset().geometry.lod){
            std::set<std::pair<unsigned,unsigned>> edges;
            for(size_t i=0;i<level.indices.size();i+=3)for(size_t j=0;j<3;j++)
                CHECK(edges.emplace(level.indices[i+j],level.indices[i+(j+1)%3]).second);
            for(auto [a,b]:edges)CHECK(edges.contains({b,a}));
        }
    });
    test(15,"empty silhouettes refused",[]{bad([]{in::measure(mask(0));});});
    test(16,"disconnected silhouette rows refused",[]{auto x=mask(32);x.data[64]=0;bad([&]{in::measure(x);});});
    test(17,"vertical gap refused",[]{auto x=mask(32);std::fill_n(x.data.begin()+4096,128,0);bad([&]{in::measure(x);});});
    test(18,"uncentered silhouette refused",[]{auto x=mask(32);std::fill_n(x.data.begin()+32,20,0);bad([&]{in::measure(x);});});
    test(19,"RGB material reference in linear color",[&]{auto q=shape;q.edit.reference=rgb;q.edit.mix=1;
        auto p=render(q).output;auto& b=p->asset().material;CHECK(b.base_color[0]==1&&b.base_color[1]==0&&b.base_color[3*b.width-2]==1);});
    test(20,"blend zero preserves original reference target",[&]{auto q=shape;q.edit.reference=rgb;q.edit.mix=0;
        CHECK(render(q).output->asset().material.base_color==render(shape).output->asset().material.base_color);});
    test(21,"triangulate planar quad",[]{auto g=in::obj(square);CHECK(g.lod[0].indices.size()==6&&g.lod[1].indices.empty());});
    test(22,"relative indices with normal and texture coordinates",[]{
        auto g=in::obj(plane+"vt 0 0\nvt 1 0\nvt 1 1\nvn 0 0 2\nf -4/1/1 -3/2/1 -2/3/1\n");
        CHECK(g.lod[0].normals[1][2]==1&&g.lod[0].corner_uv[2][1]==1);});
    test(23,"seam and split normal preservation",[]{
        auto g=in::obj(plane+"vn 0 0 1\nvn 0 0 -1\nf 1//1 2//1 3//1\nf 3//2 4//2 1//2\n");
        CHECK(g.lod[0].vertices.size()==6&&g.lod[0].normals[3][2]==-1);});
    test(24,"OBJ material paths ignored",[]{CHECK(in::obj("mtllib ignore.mtl\nusemtl placeholder\n"+square).ok);});
    test(25,"bad indices and numeric inputs",[]{
        for(auto s:{"f 0 2 3","f 1 2 7","f -5 -2 -1","f 1/1 2 3","f 1//2 2 3","v nan 1 2","v 1e12 0 0","f 1x 2 3","f 1 2 3 4 5"})
            bad([&]{in::obj(plane+s);});
    });
    test(26,"degenerate duplicate and folded polygons",[]{
        for(auto s:{"f 1 1 2","f 1 2 3\nf 3 2 1","f 1 2 4 3","curv 1 2 3"})
            bad([&]{in::obj(plane+s);});
    });
    test(27,"imported AI mesh is unchanged",[&]{
        auto p=render(model).output;CHECK(!p->report.mesh.student_samples&&p->report.material.student_samples);
        CHECK(p->asset().geometry.lod[0].vertices==in::obj(square).lod[0].vertices);});
    test(28,"V35 editable manual profile",[&]{
        auto p=render(manual).output;auto& mesh=p->asset().geometry;
        CHECK(mesh.lod[0].indices.size()==768*3&&mesh.lod[2].indices.size()==192*3);
        CHECK(std::abs(p->asset().material.roughness[0]-.32)<1e-6);});
    test(29,"manual changes update mesh",[&]{
        auto q=manual;std::get<Recipe>(q.source).rings[0].radius_mm=330;
        CHECK(std::abs(render(q).output->asset().geometry.lod[0].vertices[0][0]-.33)<1e-6);});
    test(30,"bounded profile rejects nonascending rings",[&]{
        auto q=manual;std::get<Recipe>(q.source).rings[1].y_mm=0;bad([&]{render(q);});});
    test(31,"private input file conversion",[&]{
        write_new(root/"input.mtb",encode(Recipe{}));write_new(root/"input.OBJ",square);write_new(root/"front.pgm",pixels(mask(32)));
        CHECK(std::holds_alternative<Recipe>(in::load(root/"input.mtb")));
        CHECK(std::holds_alternative<in::Obj>(in::load(root/"input.OBJ")));
        CHECK(std::holds_alternative<in::Views>(in::load(root/"front.pgm")));});
    test(32,"unknown and corrupt file handling",[&]{
        bad([&]{in::load(root/"missing.bin");});write_new(root/"bad.mtb",std::string("invalid"));bad([&]{in::load(root/"bad.mtb");});});
    test(33,"non-destructive reference asset regeneration",[&]{
        auto p=render(shape).output;auto q=model;q.source=in::Existing{p};auto b=render(q).output;
        CHECK(p->asset().geometry.lod[0].vertices==b->asset().geometry.lod[0].vertices);
        CHECK(p->asset().material.base_color!=b->asset().material.base_color);});
    test(34,"rotation translation and nonuniform scaling",[&]{
        auto q=model;q.edit.scale={2,3,1};q.edit.yaw=90;q.edit.offset={1,0,0};
        auto b=render(q).output;auto v=b->asset().geometry.lod[0].vertices[2],n=b->asset().geometry.lod[0].normals[2];
        CHECK(std::abs(v[0]-1)<1e-5&&v[1]==3&&v[2]==-2&&std::abs(n[0]-1)<1e-6);});
    test(35,"selective material overrides",[&]{
        auto q=model;q.edit.roughness=.42f;q.edit.metallic=.6f;q.edit.tint=0xff0000;
        auto b=render(q).output;auto& mt=b->asset().material;CHECK(mt.roughness[0]==.42f&&mt.metallic[0]==.6f&&mt.base_color[1]==0);});
    test(36,"invalid transformation and references",[&]{
        auto q=text;q.edit.scale[1]=0;bad([&]{render(q);});q.edit={};q.edit.yaw=NAN;bad([&]{render(q);});
        q.edit={};q.edit.reference=mask(40);bad([&]{render(q);});q.edit={};q.edit.mix=1.2;bad([&]{render(q);});});
    test(37,"Native AI Hybrid across all sources",[&]{
        auto prior=render(model).output;auto existing=model;existing.source=in::Existing{prior};
        for(auto job:{text,model,shape,manual,existing})for(auto mode:{Mode::Native,Mode::AI,Mode::Hybrid}){
            job.request.mode=mode;auto p=render(job).output;
            CHECK(p->report.prompt.student_samples==(mode==Mode::Native?0:3));CHECK(p->result.ok);
        }});
    test(38,"strict AI missing model",[&]{bad([&]{in::generate(nullptr,local,svc,model);});});
    test(39,"Hybrid no-profile fallback",[&]{CHECK(in::generate(nullptr,local,svc,shape).output->report.controls==m::Route::Native);});
    test(40,"no remote dispatch from input workspace",[&]{
        sm::AiPolicy rem;CHECK(rem.configure(sm::AiProvider::Remote,true,true));auto s=svc;s.remote.allowed=true;unsigned calls=0;
        s.remote.predict=[&](auto&){++calls;return c::Input{};};bad([&]{in::generate(&r,rem,s,shape);});CHECK(!calls);});
    test(41,"cancellation before work",[&]{
        std::stop_source s;s.request_stop();bad([&]{in::generate(&r,local,svc,shape,s.get_token());});bad([&]{in::obj(square,s.get_token());});});
    test(42,"admission and failed build refund",[&]{
        auto s=svc;s.budget=std::make_shared<Budget>(8ull<<20);bad([&]{in::generate(&r,local,s,manual);});
        auto before=svc.budget->available();auto q=model;q.source=in::Obj{"invalid"};bad([&]{render(q);});CHECK(svc.budget->available()==before);});
    test(43,"independent concurrent jobs",[&]{
        auto one=std::async(std::launch::async,[&]{return render(manual);});
        auto two=render(model);CHECK(two.output->asset().geometry.lod[0].vertices.size()==4&&one.get().output->asset().geometry.lod[0].vertices.size()>4);});
    test(44,"single-level export without duplicate meshes",[&]{
        auto dir=root/"imported";CHECK(fs::create_directory(dir));auto p=render(model).output;
        CHECK(c::export_detail::render_prompt(p->result,dir));CHECK(!fs::exists(dir/m::files[1])&&!m::manifest(dir).empty());});
    test(45,"reject partial exported LOD set",[&]{
        auto dir=root/"imported";write_new(dir/m::files[1],square);bad([&]{m::manifest(dir);});fs::remove(dir/m::files[1]);});
    test(46,"Hybrid two-view asset export",[&]{
        auto q=shape;std::get<in::Views>(q.source).side=ellipse(20);auto p=render(q).output;
        auto dir=root/"hybrid";CHECK(fs::create_directory(dir)&&c::export_detail::render_prompt(p->result,dir));
        CHECK(!m::manifest(dir).empty());});
    test(47,"reimport exported mesh",[&]{
        auto q=model;q.source=in::load(root/"hybrid"/m::files[0]);auto p=render(q).output;
        CHECK(p->asset().geometry.lod[0].indices.size()>100);});
    test(48,"source files unchanged",[&]{
        verify_file(root/"input.mtb",encode(Recipe{}));verify_file(root/"input.OBJ",square);verify_file(root/"front.pgm",pixels(mask(32)));});
    test(49,"creative and specialist weights byte-identical",[&]{
        CHECK(creative==r.export_checkpoint()&&specialists==r.specialist_runtime().export_checkpoint());});
    test(50,"learning retained and leases released",[&]{
        CHECK(local.research_enabled()&&local.sources().size()==1&&local.sources()[0].title=="preserved");
        CHECK(svc.budget->available()==(256ull<<20));});
    CHECK(passed==50);
}
