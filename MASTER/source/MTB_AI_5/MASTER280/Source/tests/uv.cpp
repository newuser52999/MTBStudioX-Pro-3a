#include "../integrations/AssetCore/models.hpp"
#include <iostream>
#include <future>
using namespace mtb::asset_core;
using namespace mtb::asset_core::models;
#define CHECK(x) require(bool(x),#x)
template<class F> void bad(F f){try{f();}catch(const Error&){return;}throw Error("unexpected success");}
struct App {
    sm::ProjectSetup conf;
    sm::AiPolicy policy;
    sm::AssetCatalog db;
    c::Runtime rt;
    unsigned reads=0;bool refuse=false,opened=true;
    auto& project(){return *this;}
    auto& ai_runtime(){return *this;}
    auto& mtb_creative(){reads++;return rt;}
    bool open()const{return opened;}
    auto& assets(){return db;}
    auto& setup(){return conf;}
    auto& ai(){return policy;}
    bool add_asset(const sm::AssetRecord& a){return !refuse&&db.add(a);}
};
int main(int argc,char** argv){
    CHECK(argc==2);fs::path root=argv[1];CHECK(fs::is_empty(root));
    App app;auto& rt=app.rt;auto& policy=app.policy;
    CHECK(policy.configure(sm::AiProvider::Local,true,false));
    CHECK(policy.set_research_enabled(true)&&policy.record_source({"offline","5","keep"}));
    auto bank=rt.export_checkpoint(),special=rt.specialist_runtime().export_checkpoint();
    constexpr Id capacity=512ull<<20;
    m::Services host;host.budget=std::make_shared<Budget>(capacity);
    auto render=[&](const Job& q){return from_engine(app,host,q);};
    auto preset=[](Form t,Mode mode=Mode::Hybrid){
        Job q;q.form=t;q.atlas.emplace();q.input.request={"high soft calm "+std::string(describe(t).material),83,mode};return q;
    };
    auto examples=root/"examples";CHECK(fs::create_directory(examples));
    unsigned passed=0;
    auto test=[&](unsigned n,std::string name,auto run){
        CHECK(n==passed+1);
        try{run();}catch(const std::exception& ex){std::cerr<<"FAIL V"<<n<<" "<<name<<" "<<ex.what()<<std::endl;throw;}
        CHECK(host.budget->available()==capacity);
        std::cout<<"PASS V"<<++passed<<" "<<name<<std::endl;
    };
    auto validate=[&](const models::Handle& h){
        CHECK(h->layouts&&mtb::geometry::glb_container_valid(h->glb));
        for(unsigned i=0;i<h->stats.levels;i++){
            auto& a=h->layouts->at(i);auto& mesh=h->preview->asset().geometry.lod[i];
            CHECK(a.corners.size()==mesh.indices.size()&&a.island.size()==h->stats.triangles[i]);
            CHECK(a.coverage>0&&a.coverage<1&&a.stretch>=1&&a.density>0);
            CHECK(a.stretch<=1/std::cos(a.angle*c::pi/180)+1.e-8);
            for(auto p:a.corners)for(float v:p)CHECK(v>0&&v<1);
            for(auto id:a.island)CHECK(id<a.tiles.size());
        }
    };
    for(auto d:forms)for(auto mode:{Mode::Native,Mode::AI,Mode::Hybrid}){
        std::string label=mode==Mode::Native?"Native":mode==Mode::AI?"Local AI":"Hybrid";
        test(passed+1,std::string(d.name)+" "+label,[&]{
            auto reads=app.reads;auto h=render(preset(d.id,mode));validate(h);
            auto& r=h->preview->report;
            CHECK(h->stats.levels==3&&r.requested==mode&&app.reads==reads+(mode!=Mode::Native));
            CHECK(r.controls==(mode==Mode::Native?m::Route::Native:m::Route::LocalCPU));
            CHECK(r.prompt.student_samples==(mode==Mode::Native?0:3));
            auto& a=h->layouts->front();
            CHECK(std::abs(a.angle-(54.-20.*double(h->preview->result.plan.control.values[2])))<1e-10);
            if(mode==Mode::Hybrid){
                std::cout<<d.name<<" islands "<<a.tiles.size()<<" splits "<<a.splits<<" coverage "<<a.coverage<<" stretch "<<a.stretch<<std::endl;
                write_new(examples/(std::string(d.name)+".glb"),h->glb);
            }
        });
    }
    for(auto d:cat::catalog)if(d.group!=cat::Group::Production){
        test(passed+1,std::string("UV0 ")+d.name,[&]{
            Job q;q.category=d.type;q.atlas.emplace().secondary=false;
            q.input.request={"low soft calm "+std::string(d.surface),83,Mode::Hybrid};
            auto h=render(q);validate(h);CHECK(h->stats.levels==3);
            for(auto n:h->stats.fallback_uv)CHECK(n==0);
        });
    }
    Job obj;obj.input.request={"metal",7,Mode::Hybrid};obj.atlas.emplace();
    std::string plane="v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nf 1 2 3 4\n";
    obj.input.source=in::Obj{plane};
    auto quad=[&]{return in::obj(plane).lod[0];};
    auto atlas=[](const c::MeshLod& mesh,uv::Options o={}){return uv::unwrap(mesh,o,.5);};
    test(51,"flat connected chart",[&]{auto h=render(obj);validate(h);
        auto& a=h->layouts->front();CHECK(a.tiles.size()==1&&a.boundary==4&&!a.cuts&&a.coverage>.99);});
    test(52,"hard fold",[&]{auto x=quad();x.vertices[x.indices[5]]={.5f,.5f,1.f};
        CHECK(atlas(x).tiles.size()==2);});
    test(53,"source seam retention",[&]{auto x=quad();for(unsigned i=3;i<6;i++)x.corner_uv[i][0]+=1;
        uv::Options o;o.respect_seams=true;CHECK(atlas(x,o).cuts==1&&atlas(x).cuts==0);});
    test(54,"nonmanifold isolation",[&]{auto x=quad();for(unsigned j=0;j<3;j++){auto k=x.indices[j];x.indices.push_back(k);}
        auto a=atlas(x);CHECK(a.nonmanifold==1&&a.tiles.size()==3);});
    test(55,"opposite winding",[&]{auto x=quad();std::swap(x.indices[4],x.indices[5]);CHECK(atlas(x).cuts==1);});
    test(56,"gutter and density",[&]{uv::Options o;o.padding=8;o.size=256;auto a=atlas(quad(),o);
        CHECK(std::abs(a.density-240)<1e-4);for(auto p:a.corners)for(auto v:p)CHECK(v>=8./256&&v<=248./256);});
    test(57,"scale invariance",[&]{auto x=quad();auto a=atlas(x);for(auto& p:x.vertices)for(auto& v:p)v*=8;
        auto b=atlas(x);CHECK(a.corners==b.corners&&a.density==b.density*8);});
    test(58,"primary tangent rebuild",[&]{auto x=quad();for(auto& p:x.corner_uv)p={0,0};auto a=atlas(x);
        auto idx=index_mesh(x,{},&a,false);CHECK(!idx.fallback_uv&&index_mesh(x).fallback_uv==2);});
    test(59,"channel length guard",[&]{auto x=quad();uv::Layout a;bad([&]{index_mesh(x,{},&a);});});
    test(60,"projected overlap",[&]{uv::Chart ch{{0,1}};uv::Tri t{uv::XY{0,0},{1,0},{0,1}};
        CHECK(!uv::clear(ch,{t,t},{}));});
    test(61,"shared edge permitted",[&]{uv::Chart ch{{0,1}};uv::Tri t{uv::XY{0,0},{1,0},{0,1}};
        uv::Tri b{uv::XY{1,0},{1,1},{0,1}};CHECK(uv::clear(ch,{t,b},{}));});
    test(62,"zero area",[&]{auto x=quad();x.indices[1]=x.indices[0];bad([&]{atlas(x);});});
    test(63,"bad index",[&]{auto x=quad();x.indices[4]=999;bad([&]{atlas(x);});});
    test(64,"NaN position",[&]{auto x=quad();x.vertices[0][0]=std::numeric_limits<float>::quiet_NaN();bad([&]{atlas(x);});});
    test(65,"incomplete indices",[&]{auto x=quad();x.indices.push_back(0);bad([&]{atlas(x);});});
    test(66,"empty input",[&]{bad([&]{atlas(c::MeshLod{});});});
    test(67,"invalid resolution",[&]{for(auto n:{0u,32u,100u,16384u}){uv::Options o;o.size=n;bad([&]{atlas(quad(),o);});}});
    test(68,"invalid padding",[&]{uv::Options o;o.padding=0;bad([&]{atlas(quad(),o);});o.padding=257;bad([&]{atlas(quad(),o);});});
    test(69,"invalid angle",[&]{uv::Options o;for(double v:{-1.,1.,76.,std::numeric_limits<double>::infinity()}){o.angle=v;bad([&]{atlas(quad(),o);});}});
    test(70,"no room for padding",[&]{auto q=preset(Form::Wheel);q.atlas->size=64;q.atlas->padding=8;bad([&]{render(q);});});
    test(71,"8192 pixel atlas",[&]{auto q=obj;q.atlas->size=8192;CHECK(render(q)->layouts->front().density>8185);});
    test(72,"manual angle override",[&]{auto q=preset(Form::Nut);q.atlas->angle=33;CHECK(render(q)->layouts->front().angle==33);});
    test(73,"detail changes projection limit",[&]{auto x=quad();CHECK(uv::unwrap(x,{},0).angle>uv::unwrap(x,{},1).angle);});
    test(74,"deterministic export",[&]{auto q=preset(Form::Nut);CHECK(render(q)->glb==render(q)->glb);});
    test(75,"optional atlas disabled",[&]{auto q=obj;q.atlas.reset();auto h=render(q);ExportInfo info;
        CHECK(!h->layouts&&h->glb==encode_model(h->preview->asset(),info));});
    test(76,"cancellation",[&]{std::stop_source s;s.request_stop();bad([&]{uv::unwrap(quad(),{},.5,s.get_token());});});
    test(77,"budget rollback",[&]{auto h=host;h.budget=std::make_shared<Budget>(150ull<<20);
        bad([&]{from_engine(app,h,obj);});CHECK(h.budget->available()==150ull<<20);});
    test(78,"GPU fallback",[&]{auto q=obj;q.input.request.device=m::Device::GPU;
        CHECK(render(q)->preview->report.controls==m::Route::LocalCPU);});
    test(79,"NPU fallback",[&]{auto q=obj;q.input.request.device=m::Device::NPU;
        CHECK(render(q)->preview->report.fallback==m::Reason::DeviceUnavailable);});
    test(80,"disabled local runtime",[&]{sm::AiPolicy off;auto q=obj;q.input.request.mode=Mode::AI;bad([&]{models::generate(nullptr,off,host,q);});});
    test(81,"Hybrid native fallback",[&]{sm::AiPolicy off;auto h=models::generate(nullptr,off,host,obj);validate(h);CHECK(h->preview->report.controls==m::Route::Native);});
    test(82,"remote refusal",[&]{sm::AiPolicy p;CHECK(p.configure(sm::AiProvider::Remote,true,true));bad([&]{models::generate(nullptr,p,host,obj);});});
    test(83,"learned input geometry",[&]{Job q;q.atlas.emplace();q.input.request={"low soft calm rock stone",71,Mode::AI};
        auto h=render(q);validate(h);CHECK(h->preview->report.mesh.student_samples>0);});
    test(84,"primary and secondary distinct",[&]{auto q=obj;q.atlas->secondary=false;CHECK(render(q)->glb!=render(obj)->glb);});
    Id id=0;auto save=[&]{return models::publish(app,root,render(obj),app.conf.engine,"UV plane");};
    test(85,"UV publication",[&]{auto row=save();id=row.id;CHECK(row.status==Result::Added);});
    test(86,"repeat deduplicated",[&]{CHECK(save().status==Result::Reused&&app.db.records().size()==1);});
    test(87,"exact reopen",[&]{CHECK(models::reopen(app.db,root,id)==render(obj)->glb);});
    test(88,"corrupt atlas file rejected",[&]{std::ofstream(root/m::directory(id)/"model.glb",std::ios::app|std::ios::binary).put('X');
        bad([&]{models::reopen(app.db,root,id);});});
    test(89,"creative and specialist checkpoints unchanged",[&]{CHECK(rt.export_checkpoint()==bank&&rt.specialist_runtime().export_checkpoint()==special);});
    test(90,"learning retained",[&]{CHECK(policy.research_enabled()&&policy.sources().size()==1&&policy.sources().front().title=="keep");});
    CHECK(passed==90);
}
