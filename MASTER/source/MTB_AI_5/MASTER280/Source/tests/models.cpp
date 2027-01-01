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
    constexpr Id capacity=384ull<<20;
    m::Services host;host.budget=std::make_shared<Budget>(capacity);
    auto render=[&](const Job& q){return from_engine(app,host,q);};
    auto preset=[](Form t,Mode mode=Mode::Hybrid){
        Job q;q.form=t;q.input.request={"high soft calm "+std::string(describe(t).material),83,mode};return q;
    };
    auto examples=root/"examples";CHECK(fs::create_directory(examples));
    unsigned passed=0;
    auto test=[&](unsigned n,std::string name,auto run){
        CHECK(n==passed+1);
        try{run();}catch(const std::exception& ex){std::cerr<<"FAIL V"<<n<<" "<<name<<" "<<ex.what()<<std::endl;throw;}
        CHECK(host.budget->available()==capacity);
        std::cout<<"PASS V"<<++passed<<" "<<name<<std::endl;
    };
    std::set<Id> distinct;
    for(auto d:forms)for(auto mode:{Mode::Native,Mode::AI,Mode::Hybrid}){
        std::string label=mode==Mode::Native?"Native":mode==Mode::AI?"Local AI":"Hybrid";
        test(1+unsigned(d.id)*3+unsigned(mode),std::string(d.name)+" "+label,[&]{
            auto reads=app.reads;
            auto x=render(preset(d.id,mode));auto& r=x->preview->report;
            CHECK(parse(d.name)==d.id&&r.requested==mode&&app.reads==reads+(mode!=Mode::Native));
            CHECK(r.controls==(mode==Mode::Native?m::Route::Native:m::Route::LocalCPU));
            CHECK(r.prompt.student_samples==(mode==Mode::Native?0:3));
            CHECK((r.material.student_samples>0)==(mode!=Mode::Native)&&!r.mesh.student_samples);
            CHECK(mtb::geometry::glb_container_valid(x->glb)&&x->stats.levels==3);
            unsigned last=40001;
            for(unsigned i=0;i<3;i++){
                CHECK(x->stats.points[i]>0&&x->stats.triangles[i]<last&&x->stats.triangles[i]>0);
                CHECK(!x->stats.fallback_uv[i]);last=x->stats.triangles[i];
                CHECK(x->stats.box.low[i]<x->stats.box.high[i]);
            }
            if(mode==Mode::Hybrid){
                CHECK(distinct.insert(fingerprint(x->glb)).second);
                write_new(examples/(std::string(d.name)+".glb"),x->glb);
            }
        });
    }
    Job text;text.input.request={"low soft calm rock stone",71,Mode::AI};
    Job obj;obj.input.request={"metal",7,Mode::Hybrid};
    obj.input.source=in::Obj{"v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nf 1 2 3 4\n"};
    auto mask=[](int radius){
        in::Raster r{128,128,1,Bytes(128*128)};
        for(int y=0;y<128;y++){
            double t=1-(y+.5)/64.;
            int w=std::max(1,int(std::lround(radius*std::sqrt(1-t*t))));
            for(int x=64-w;x<64+w;x++)r.data[y*128+x]=255;
        }
        return r;
    };
    test(25,"text learned geometry",[&]{auto p=render(text);CHECK(p->preview->report.mesh.student_samples>0);});
    test(26,"Hybrid block",[&]{auto q=text;q.input.request={"block metal",43,Mode::Hybrid};
        auto p=render(q);CHECK(p->preview->report.mesh.student_samples&&p->stats.levels==3);});
    test(27,"Native turned mesh",[&]{auto q=text;q.input.request={"lathe wood",42,Mode::Native};
        CHECK(!render(q)->preview->report.mesh.student_samples);});
    test(28,"single-view model",[&]{auto q=obj;q.input.source=in::Views{mask(32),{}};
        auto h=render(q);CHECK(h->trace.front_fit&&!h->trace.side_fit);});
    test(29,"two-view unequal radii",[&]{auto q=obj;q.input.source=in::Views{mask(32),mask(16)};
        auto h=render(q);CHECK(h->trace.front_fit&&h->trace.side_fit&&h->stats.box.high[0]>h->stats.box.high[2]);});
    test(30,"OBJ single LOD",[&]{auto h=render(obj);CHECK(h->stats.levels==1&&h->stats.triangles[0]==2&&h->stats.points[0]==4);});
    test(31,"V35 manual profile",[&]{auto q=obj;q.input.source=Recipe{};auto h=render(q);
        CHECK(h->stats.levels==3&&h->kind==sm::AssetKind::Building);});
    test(32,"reuse existing geometry without mutation",[&]{auto h=render(text);auto original=h->glb;
        auto q=obj;q.input.source=in::Existing{h->preview};q.input.edit.scale.fill(2);
        auto x=render(q);CHECK(x->stats.box.high[0]==2*h->stats.box.high[0]&&original==h->glb);});
    test(33,"26 V60 geometric presets to GLB",[&]{
        unsigned count=0;std::set<Id> ids;
        for(auto d:cat::catalog)if(d.group!=cat::Group::Production){
            Job q;q.category=d.type;q.input.request={"low soft calm "+std::string(d.surface),83,Mode::Hybrid};
            auto h=render(q);CHECK(h->kind==d.kind&&h->stats.levels==3&&ids.insert(fingerprint(h->glb)).second);++count;
        }CHECK(count==26);
    });
    test(34,"non-model companions stay on V60 path",[&]{Job q;q.category=cat::Type::Sound;bad([&]{render(q);});});
    test(35,"reject ambiguous source",[&]{auto q=obj;q.form=Form::Nut;bad([&]{render(q);});
        q.input.source=std::monostate{};q.category=cat::Type::Oak;bad([&]{render(q);});});
    test(36,"unknown form and prompt refusal",[&]{bad([]{parse("unsupported");});bad([]{describe(Form::Count);});
        auto q=preset(Form::Nut);q.input.request.prompt="rock stone";bad([&]{render(q);});});
    test(37,"deterministic regeneration",[&]{auto h=render(preset(Form::Nut));verify_file(examples/"nut.glb",h->glb);});
    test(38,"seed changes swept model",[&]{auto q=preset(Form::Knot);auto a=render(q);q.input.request.seed++;
        auto b=render(q);CHECK(a->preview->asset().geometry.lod[0].vertices!=b->preview->asset().geometry.lod[0].vertices);});
    test(39,"transformed bounds",[&]{auto q=obj;q.input.edit.scale={2,3,1};q.input.edit.offset={1,5,-2};
        auto h=render(q);CHECK((h->stats.box.high==Triple{3,8,-2}));});
    test(40,"reference color and PBR override",[&]{auto q=preset(Form::Coil);
        q.input.edit.reference=in::Raster{1,1,3,{255,0,0}};q.input.edit.mix=1;
        q.input.edit.metallic=.25;q.input.edit.roughness=.5;
        auto h=render(q);auto& a=h->preview->asset().material;
        CHECK(a.base_color[0]==1&&a.base_color[1]==0&&a.metallic[0]==.25f&&a.roughness[0]==.5f);});
    Rail line{{{0,0,0},{0,1,0},{0,2,0}},{.3,.2,.1}};
    test(41,"straight parallel transport",[&]{auto f=frames(line);CHECK(c::dot(f[0].normal,f[2].normal)>.999999);});
    test(42,"tapered rail with flat caps",[&]{c::MeshLod a;Builder{a,{}}.tube(line,16,cat::Blue);
        CHECK(a.indices.size()==288&&a.vertices.size()==82);});
    test(43,"reject reversing rail",[&]{auto x=line;x.center[2]=x.center[0];bad([&]{frames(x);});});
    test(44,"reject duplicate rail point",[&]{auto x=line;x.center[2]=x.center[1];bad([&]{frames(x);});});
    test(45,"reject invalid cross section",[&]{auto x=line;x.radius[0]=0;bad([&]{frames(x);});x.radius.clear();bad([&]{frames(x);});});
    test(46,"closed frame orthogonality",[&]{Rail circle;circle.loop=true;
        for(int j=0;j<40;j++){double a=tau*j/40;circle.center.push_back({std::cos(a),std::sin(2*a)*.2,std::sin(a)});circle.radius.push_back(.1);}
        auto f=frames(circle);for(auto& t:f)CHECK(std::abs(c::dot(t.normal,t.tangent))<1e-6&&c::dot(c::cross(t.tangent,t.normal),t.binormal)>.99999);
        CHECK(c::dot(f.front().normal,f.back().normal)>.95);});
    test(47,"seam and cap corner preservation",[&]{c::MeshLod a;Builder{a,{}}.tube(line,16,cat::Blue);
        auto h=index_mesh(a);CHECK(h.points.size()==85&&h.indices.size()==a.indices.size());});
    test(48,"tangent orthogonality",[&]{auto h=render(preset(Form::Turbine));auto a=index_mesh(h->preview->asset().geometry.lod[0]);
        for(auto& p:a.points)CHECK(std::abs(c::dot(in::wide(p.n),p.tangent))<1e-5&&std::abs(length(p.tangent)-1)<1e-5);});
    test(49,"degenerate UV fallback",[&]{auto h=render(obj);auto l=h->preview->asset().geometry.lod[0];
        for(auto& v:l.corner_uv)v={0,0};
        auto indexed=index_mesh(l);CHECK(indexed.fallback_uv==2);});
    test(50,"bad triangle and index rejection",[&]{auto h=render(obj);auto l=h->preview->asset().geometry.lod[0];
        l.indices[0]=l.indices[1];bad([&]{index_mesh(l);});l.indices[0]=100;bad([&]{index_mesh(l);});});
    test(51,"nonfinite vector refusal",[&]{auto h=render(obj);auto l=h->preview->asset().geometry.lod[0];
        l.normals[0][1]=std::numeric_limits<float>::quiet_NaN();bad([&]{index_mesh(l);});});
    test(52,"invalid edit before generation",[&]{auto q=obj;q.input.edit.scale[0]=-1;bad([&]{render(q);});});
    test(53,"CPU route when accelerator unavailable",[&]{for(auto d:{m::Device::GPU,m::Device::NPU}){
        auto q=preset(Form::Nut,Mode::AI);q.input.request.device=d;auto h=render(q);
        CHECK(h->preview->report.controls==m::Route::LocalCPU&&h->preview->report.fallback==m::Reason::DeviceUnavailable);}});
    test(54,"missing AI and Hybrid fallback",[&]{sm::AiPolicy disabled;
        auto h=models::generate(nullptr,disabled,host,preset(Form::Nut));CHECK(h->preview->report.controls==m::Route::Native);
        bad([&]{models::generate(nullptr,disabled,host,preset(Form::Nut,Mode::AI));});});
    test(55,"remote provider never called",[&]{sm::AiPolicy p;CHECK(p.configure(sm::AiProvider::Remote,true,true));
        auto s=host;unsigned calls=0;s.remote.allowed=true;s.remote.predict=[&](auto&){calls++;return c::Input{};};
        bad([&]{models::generate(nullptr,p,s,preset(Form::Bolt));});CHECK(!calls);});
    test(56,"cancel before runtime access",[&]{std::stop_source s;s.request_stop();auto n=app.reads;
        bad([&]{from_engine(app,host,text,s.get_token());});CHECK(app.reads==n);});
    test(57,"reservation rollback on short budget",[&]{auto s=host;s.budget=std::make_shared<Budget>((96ull<<20)-1);
        bad([&]{from_engine(app,s,preset(Form::Bolt));});CHECK(s.budget->available()==(96ull<<20)-1);});
    test(58,"concurrent read-only parity",[&]{auto task=[&]{return models::generate(&rt,policy,host,preset(Form::Vessel));};
        auto other=std::async(std::launch::async,task);auto x=task();CHECK(other.get()->glb==x->glb);});
    auto engine=app.conf.engine;Id saved=0;auto q=preset(Form::Nut);
    auto store=[&](const Job& job){return publish(app,root,render(job),engine,"Threaded Nut");};
    test(59,"transactional model registration",[&]{auto r=store(q);saved=r.id;CHECK(saved&&r.status==Result::Added);});
    test(60,"duplicate model reuse",[&]{auto r=store(q);CHECK(r.status==Result::Reused&&r.id==saved&&app.db.records().size()==1);});
    test(61,"same name different content",[&]{bad([&]{store(preset(Form::Canister));});CHECK(app.db.records().size()==1);});
    test(62,"reopen exact model bytes",[&]{verify_file(examples/"nut.glb",reopen(app.db,root,saved));});
    test(63,"wrong profile refused",[&]{bad([&]{publish(app,root,render(obj),sm::EngineId::Fighting,"Other");});});
    test(64,"closed project refused",[&]{app.opened=false;bad([&]{render(text);});app.opened=true;});
    test(65,"failed registration removes all staged files",[&]{app.refuse=true;auto dir=root/"failed";CHECK(fs::create_directory(dir));
        bad([&]{publish(app,dir,render(obj),engine,"Obj");});CHECK(fs::is_empty(dir));app.refuse=false;});
    test(66,"same-size corruption blocks reopen and reuse",[&]{auto p=root/m::directory(saved)/"model.glb";auto bytes=m::read_piece(p);
        {std::fstream f(p,std::ios::binary|std::ios::in|std::ios::out);f.seekp(100);f.put(char(bytes[100]^1));}
        bad([&]{reopen(app.db,root,saved);});bad([&]{store(q);});fs::remove(p);write_new(p,bytes);});
    test(67,"model package rejects stray files",[&]{auto p=root/m::directory(saved)/"extra";write_new(p,std::string("unexpected"));
        bad([&]{reopen(app.db,root,saved);});fs::remove(p);});
    test(68,"cancelled publish leaves no staging",[&]{std::stop_source s;s.request_stop();
        bad([&]{publish(app,root,render(q),engine,"Other",s.get_token());});CHECK(!fs::exists(root/".mtb-asset-staging"));});
    test(69,"creative and specialist banks unchanged",[&]{CHECK(rt.export_checkpoint()==bank&&rt.specialist_runtime().export_checkpoint()==special);});
    test(70,"retained learning and one final record",[&]{CHECK(policy.research_enabled()&&policy.sources().size()==1&&
        policy.sources().front().title=="keep"&&app.db.records().size()==1);m::verify_saved(app.db,root,saved);});
    CHECK(passed==70);
}
