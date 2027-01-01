#include "../integrations/AssetCore/categories.hpp"
#include <iostream>
#include <future>
using namespace mtb::asset_core;
using namespace mtb::asset_core::categories;
#define CHECK(e) require(bool(e),#e)
template<class F> void rejected(F f){
    try{f();}catch(const Error&){return;}throw Error("unexpected success");
}
struct Session {
    sm::ProjectSetup config;
    sm::AssetCatalog db;
    sm::AiPolicy policy;
    bool refuse=false;
    bool open()const{return true;}
    auto& assets(){return db;}
    auto& setup(){return config;}
    auto& ai(){return policy;}
    bool add_asset(const sm::AssetRecord& a){return !refuse&&db.add(a);}
};
struct App {
    Session session;
    c::Runtime rt;
    unsigned reads=0;
    auto& project(){return session;}
    auto& ai_runtime(){return *this;}
    auto& mtb_creative(){reads++;return rt;}
};
int main(int argc,char** argv){
    CHECK(argc==2);fs::path root=argv[1];CHECK(fs::is_empty(root));
    App app;auto& session=app.session;auto& policy=session.policy;
    CHECK(policy.configure(sm::AiProvider::Local,true,false));
    CHECK(policy.set_research_enabled(true)&&policy.record_source({"local","7","retain"}));
    auto creative=app.rt.export_checkpoint(),specialists=app.rt.specialist_runtime().export_checkpoint();
    m::Services host;host.budget=std::make_shared<Budget>(192ull<<20);
    auto make=[&](Type type,Mode mode=Mode::Hybrid,Id seed=83){
        in::Job job;job.request={"low soft calm "+std::string(describe(type).surface),seed,mode};
        return from_engine(type,app,host,job);
    };
    unsigned passed=0;
    auto test=[&](unsigned i,const char* name,auto f){
        CHECK(i==passed+1);try{f();}catch(const std::exception& e){
            std::cerr<<"FAIL V"<<i<<" "<<name<<" "<<e.what()<<std::endl;throw;
        }
        std::cout<<"PASS V"<<++passed<<" "<<name<<std::endl;
    };
    std::set<std::string> names;
    std::set<Id> ids;
    std::array<Id,catalog.size()> published{};
    auto engine=session.config.engine;
    auto save=[&](const Item& item){return publish(session,root,item,engine,describe(item.type).name);};
    auto path=[&](Type type){return root/m::directory(published[unsigned(type)]);};
    auto views=root/"views";CHECK(fs::create_directory(views));
    for(auto d:catalog)test(1+unsigned(d.type),d.name,[&]{
        CHECK(names.insert(d.name).second&&parse(d.name)==d.type);
        const unsigned before=app.reads;
        for(auto mode:{Mode::Native,Mode::AI,Mode::Hybrid}){
            auto item=make(d.type,mode);auto& a=item.output->asset();auto& report=item.output->report;
            CHECK(a.geometry.ok&&a.material.ok&&report.requested==mode);
            CHECK(report.controls==(mode==Mode::Native?m::Route::Native:m::Route::LocalCPU));
            CHECK(report.prompt.student_samples==(mode==Mode::Native?0:3));
            CHECK((report.material.student_samples>0)==(mode!=Mode::Native));
            CHECK(!report.mesh.student_samples);
            CHECK(app.reads==before+unsigned(mode));
            for(int axis=0;axis<3;axis++)CHECK(item.bounds.low[axis]<item.bounds.high[axis]);
            auto& lod=a.geometry.lod;CHECK(lod[0].indices.size()>lod[1].indices.size()&&lod[1].indices.size()>lod[2].indices.size());
            if(mode==Mode::Hybrid){
                auto entry=save(item);CHECK(entry.status==Result::Added&&ids.insert(entry.id).second);
                published[unsigned(d.type)]=entry.id;
                auto* rec=session.db.find(entry.id);
                CHECK(rec&&rec->kind==d.kind&&rec->logical_name==d.name&&fs::exists(root/rec->relative_source));
                m::verify_saved(session.db,root,entry.id);
                auto image=bitmap(item,1,160);size_t covered=0;
                for(size_t i=125;i<image.size();i+=4)covered+=image[i]>0;
                CHECK(d.type==Type::Texture ? covered==160*160 : covered>30&&covered<160*160);
                write_new(views/(std::string(d.name)+".bmp"),image);
            }
        }
    });
    test(37,"stable group counts and lookup errors",[&]{
        std::array<unsigned,4> n{};for(auto& d:catalog)++n[unsigned(d.group)];
        CHECK(n[0]==8&&n[1]==10&&n[2]==8&&n[3]==10);
        rejected([]{parse("bad");});rejected([]{describe(Type::Count);});
    });
    test(38,"repeated input reuses exact package",[&]{
        auto r=save(make(Type::Rover));CHECK(r.status==Result::Reused&&r.id==published[unsigned(Type::Rover)]);
        CHECK(session.db.records().size()==36);
    });
    test(39,"seed variation without overwrite",[&]{
        auto a=make(Type::Oak),b=make(Type::Oak,Mode::Hybrid,100);
        CHECK(a.output->asset().geometry.lod[0].vertices!=b.output->asset().geometry.lod[0].vertices);
        rejected([&]{save(b);});m::verify_saved(session.db,root,published[0]);
    });
    test(40,"invalid inputs and mode refusal",[&]{
        in::Job job;job.source=Recipe{};rejected([&]{from_engine(Type::Cabin,app,host,job);});
        job.source=std::monostate{};job.request.prompt="unknown";rejected([&]{from_engine(Type::Cabin,app,host,job);});
        rejected([&]{make(Type::Pine,Mode(9));});
    });
    test(41,"no AI profile fallback and strict AI refusal",[&]{
        in::Job job;sm::AiPolicy disabled;
        auto r=generate(Type::Rover,nullptr,disabled,host,job);CHECK(r.output->report.controls==m::Route::Native);
        job.request.mode=Mode::AI;rejected([&]{generate(Type::Rover,nullptr,disabled,host,job);});
    });
    test(42,"remote disabled for categories",[&]{
        in::Job job;sm::AiPolicy rem;CHECK(rem.configure(sm::AiProvider::Remote,true,true));
        unsigned calls=0;auto s=host;s.remote.allowed=true;s.remote.predict=[&](auto&){calls++;return c::Input{};};
        rejected([&]{generate(Type::Pine,nullptr,rem,s,job);});CHECK(calls==0);
    });
    test(43,"stage pickup and duplicate rejection",[&]{
        mtb::stage::InteractiveStage stage;auto x=object(make(Type::Collectible),1);
        CHECK(stage.add(x)&&!stage.add(x)&&stage.pickup(1,4,x.visual.bounds)&&stage.find(1)->carrier==4);
    });
    test(44,"destructible crate damage",[&]{
        mtb::stage::InteractiveStage stage;CHECK(stage.add(object(make(Type::Crate),5)));
        bool gone=false;CHECK(stage.damage(5,60,gone)&&!gone&&stage.damage(5,40,gone)&&gone);
    });
    test(45,"interactive door passage",[&]{
        mtb::stage::InteractiveStage stage;CHECK(stage.add(object(make(Type::Door),7)));
        CHECK(!stage.door_passable(7)&&stage.set_door_open(7,true));
        for(int i=0;i<60;i++)CHECK(stage.advance_doors(1./120));
        CHECK(stage.door_passable(7));
    });
    test(46,"moving platform step",[&]{
        mtb::stage::InteractiveStage stage;auto x=object(make(Type::Platform),8);
        CHECK(stage.add(x)&&stage.advance_platforms(.2));
        CHECK(std::abs(stage.find(8)->visual.bounds.x-x.visual.bounds.x-.25)<1e-8);
    });
    test(47,"hazard damage at 120 Hz",[&]{
        mtb::stage::InteractiveStage stage;auto x=object(make(Type::Hazard),9);
        CHECK(stage.add(x));CHECK(std::abs(stage.hazard_damage(9,x.visual.bounds,1./120)-16./120)<1.e-10);
    });
    test(48,"8-facing sprite sheet, transparency and spacing",[&]{
        auto a=atlas(Type::Sheet);auto data=m::read_piece(path(Type::Sheet)/"sprite.bmp");
        CHECK(a.valid()&&a.frames.size()==8&&data.size()==122+128*1024*4);
        std::set<Id> facing;
        for(unsigned i=0;i<8;i++){
            CHECK(a.frame_for(i,1000)==i&&a.frames[i].y==128*i);
            facing.insert(fingerprint(std::span(data).subspan(122+i*65536,65536)));
        }
        CHECK(facing.size()==8);rejected([]{atlas(Type::Oak);});
    });
    test(49,"animation and camera samples",[&]{
        for(auto t:{Type::Animation,Type::Camera}){
            auto s=motion(t);CHECK(std::count(s.begin(),s.end(),'\n')==482);
            verify_file(path(t)/"motion.csv",s);
        }
    });
    test(50,"pendulum constraint over 481 samples",[&]{
        std::istringstream in(motion(Type::Simulation));std::string line;std::getline(in,line);unsigned count=0;
        while(std::getline(in,line)){
            std::replace(line.begin(),line.end(),',',' ');std::istringstream row(line);unsigned i;double x,y;
            CHECK(row>>i>>x>>y);CHECK(i==count++&&std::abs(std::hypot(x,y-2)-1.5)<1e-9);
        }CHECK(count==481);
    });
    test(51,"local sound effect and audio binding",[&]{
        auto item=make(Type::Sound);CHECK(item.sound&&item.sound->rate==24000&&item.sound->evidence.student_samples);
        auto bytes=m::read_piece(path(Type::Sound)/"effect.wav");
        CHECK(bytes.size()==44+item.sound->stereo_pcm.size()*2&&bytes[0]=='R'&&bytes[8]=='W');
        sm::AudioBindingCatalog audio;CHECK(audio.bind({4,27,published[unsigned(Type::Sound)],1},session.db));
    });
    test(52,"light and particle descriptors",[&]{
        CHECK(metadata(make(Type::Lamp)).find("kelvin 3200")!=std::string::npos);
        CHECK(metadata(make(Type::Particles)).find("lifetime_s")!=std::string::npos);
    });
    test(53,"cancellation before profile read",[&]{
        std::stop_source s;s.request_stop();auto before=app.reads;
        rejected([&]{from_engine(Type::Camera,app,host,{},s.get_token());});CHECK(before==app.reads);
    });
    test(54,"shared memory admission and release",[&]{
        auto tmp=host;tmp.budget=std::make_shared<Budget>(32ull<<20);
        {auto r=from_engine(Type::Door,app,tmp,{});CHECK(!tmp.budget->available());
         rejected([&]{from_engine(Type::Door,app,tmp,{});});}
        CHECK(tmp.budget->available()==32ull<<20);
    });
    test(55,"failed registration rolls back companions",[&]{
        Session other;other.refuse=true;auto sub=root/"rollback";CHECK(fs::create_directory(sub));
        auto sound=make(Type::Sound);rejected([&]{publish(other,sub,sound,engine,"fx");});
        CHECK(fs::is_empty(sub)&&other.db.records().empty());
    });
    test(56,"concurrent read-only inference parity",[&]{
        auto work=[&]{return generate(Type::Rover,&app.rt,policy,host,{});};
        auto task=std::async(std::launch::async,work);auto first=work(),second=task.get();
        CHECK(first.output->asset().geometry.lod[0].vertices==second.output->asset().geometry.lod[0].vertices);
        CHECK(first.output->asset().material.base_color==second.output->asset().material.base_color);
    });
    test(57,"corrupt category data and failed reuse",[&]{
        auto dir=path(Type::Pine);auto target=dir/"category.mtb";auto bytes=m::read_piece(target);
        {std::fstream f(target,std::ios::in|std::ios::out|std::ios::binary);f.put('!');}
        rejected([&]{m::verify_saved(session.db,root,published[unsigned(Type::Pine)]);});rejected([&]{save(make(Type::Pine));});
        fs::remove(target);write_new(target,bytes);m::verify_saved(session.db,root,published[unsigned(Type::Pine)]);
    });
    test(58,"fixed category profile and source isolation",[&]{
        auto a=make(Type::Road);rejected([&]{publish(session,root,a,sm::EngineId::Fighting,"test");});
        CHECK(!fs::exists(root/".mtb-asset-staging")&&session.db.records().size()==36);
    });
    test(59,"retained creative and specialist banks",[&]{
        CHECK(app.rt.export_checkpoint()==creative&&app.rt.specialist_runtime().export_checkpoint()==specialists);
    });
    test(60,"retained learning, final catalogue and budgets",[&]{
        CHECK(policy.research_enabled()&&policy.sources().size()==1&&policy.sources().front().title=="retain");
        CHECK(host.budget->available()==(192ull<<20));for(auto id:published)m::verify_saved(session.db,root,id);
    });
    CHECK(passed==60);
}
