// © 2026 MTBSTUDIOX
#include "fight.hpp"
#include "contact.hpp"
#include "fighting_dynamic_hitboxes.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace mtb::fighting::v50 {
namespace {
namespace adv=ph::advanced;
using V=ph::Vec;
constexpr double mass=75, radius=.32;
constexpr unsigned valid_keys=attack|block|parry|grab|15u;
void require(bool ok){ if(!ok)throw std::runtime_error("fighting invariant"); }
bool valid(Pad a){
    return a.x>=-1000&&a.x<=1000&&a.depth>=-1000&&a.depth<=1000&&
           !(a.buttons&~valid_keys)&&((a.buttons&3)!=3)&&((a.buttons&12)!=12);
}
bool valid(const Rules& r){
    unsigned n=unsigned(r.size);
    if((n!=1&&n!=3&&n!=6)||!r.local||r.local>4||r.remote>seats-r.local||
       r.delay>max_delay||!r.health||r.health>1000000||r.budget_mib<4||r.budget_mib>32768||
       !(r.spacing>=.65&&r.spacing<=12)||unsigned(r.backend)>2||
       unsigned(r.route)>2||unsigned(r.dimension)>2||(r.wave&&r.wave!=32&&r.wave!=64))return false;
    for(auto b:r.prior)if(b.attacked>b.observed||b.observed>4096)return false;
    for(unsigned i=0;i<n;++i){
        for(auto& side:r.owner)if(side[i]!=cpu&&side[i]>=r.local+r.remote)return false;
        for(unsigned j=0;j<n;++j)if(r.owner[0][i]!=cpu&&r.owner[0][i]==r.owner[1][j])return false;
    }
    return true;
}
struct Status {
    Reaction reaction=Reaction::Free;
    unsigned left=0, previous=0, window=0;
    V kick{};
    bool locked()const{return left!=0;}
};
struct State {
    MatchRuntime match;
    PreviewFacing facing;
    Frame out;
    std::array<Status,2> status{};
    std::array<bool,2> connected{};
    std::array<Inputs,max_delay> delay{};
    std::array<Rules::Prior,8> bins{};
};
struct Entry {
    std::shared_ptr<const State> before;
    std::string checkpoint;
    Inputs raw;
};
unsigned owner(const Rules& r,const State& s,unsigned i){
    auto k=s.match.roster().round().active(i+1);
    return k<unsigned(r.size)?r.owner[i][k]:cpu;
}
double distance(V a,V b){return std::hypot(a.x-b.x,a.z-b.z);}
int sign(double x){return (x>0)-(x<0);}
void observe(Rules::Prior& bin,bool strike){
    // Bounded conditional attack-frequency model. Decay without storing inputs
    // outside the rollback window. All counts belong to the simulated state.
    if(bin.observed==4096){bin.observed/=2;bin.attacked/=2;}
    ++bin.observed;
    if(strike)++bin.attacked;
}
struct Plan {Pad native{}, local{};bool informed=false;};
Plan plan(const State& s,unsigned i,unsigned context){
    auto& f=s.out.fighter;
    auto me=f[i].position,other=f[1-i].position;
    double gap=distance(me,other);
    Plan a;
    if(gap>1.08){
        a.native.x=sign(other.x-me.x)*700;
        a.native.depth=sign(other.z-me.z)*650;
    }else if(s.out.tick%26==0)a.native.buttons=attack;
    a.local=a.native;
    auto b=s.bins[context];
    if(b.observed<4)return a;
    a.informed=true;
    // Beta(1,1) posterior, integer threshold. Only earlier ticks are visible.
    bool danger=5*(b.attacked+1)>=2*(b.observed+2);
    if(danger&&gap<1.55){
        a.local={-sign(other.x-me.x)*350,0,block};
        if(!s.status[i].window&&s.out.tick%12==0)a.local.buttons|=parry;
    }else if(gap<=1.08){
        a.local.buttons=s.out.tick%22==0?attack:0;
    }else{
        a.local.x=sign(other.x-me.x)*900;
        a.local.depth=sign(other.z-me.z)*800;
    }
    return a;
}
V drive(Pad a,const ph::Body& b,Dimension dim){
    const auto& q=b.sphere.body;
    double x=a.x*.001,z=dim==Dimension::TwoD?0:a.depth*.001;
    double k=4/std::max(1.,std::hypot(x,z));
    // Brake within the lane or arena. Static walls also catch external impulses.
    double edge=dim==Dimension::TwoPointFiveD?.7:4.45;
    auto axis=[](double goal,double pos,double v,double limit){
        double target=std::clamp(goal,std::min(0.,(-limit-pos)*10),std::max(0.,(limit-pos)*10));
        return mass*std::clamp((target-v)*18.,-85.,85.);
    };
    return {axis(x*k,q.position.x,q.velocity.x,7.4),0,axis(z*k,q.position.z,q.velocity.z,edge)};
}
void refresh(State& s,const Rules& r,const ph::Runtime& world){
    auto scene=world.bodies();
    auto stats=world.stats();
    auto& f=s.out;
    f.tick=stats.ticks;f.phase=stats.phase;f.contacts=unsigned(stats.contacts);
    f.round=s.match.roster().round().state();
    for(unsigned i=0;i<2;++i){
        auto& a=f.fighter[i];auto& b=scene.at(i).sphere.body;
        a.position=b.position;a.velocity=b.velocity;
        auto h=s.match.roster().active_health(i+1);
        a.hp=h?h->hp:0;
        a.member=s.match.roster().round().active(i+1);
        a.owner=owner(r,s,i);
        a.move=s.match.move_id(i+1);
        double speed=std::hypot(b.velocity.x,b.velocity.z);
        a.animation=s.match.pose(i+1,speed>.04,speed>2.7);
        a.reaction=h?s.status[i].reaction:Reaction::Out;
    }
}
}
struct Session::Impl {
    Rules rules;
    ph::Kernel kernel=nullptr;
    ph::Runtime world;
    adv::Setup shape;
    std::shared_ptr<const State> now;
    std::array<std::shared_ptr<const Entry>,history> log{};
    unsigned count=0;
    void init(const Rules& r,ph::Kernel k){
        require(valid(r));rules=r;kernel=k;
        ph::Config c;
        c.project.project_name="Fighting";
        c.project.engine=ph::Profile::Fighting;c.project.dimension=r.dimension;
        c.project.local_players=r.local;c.remote_players=r.remote;c.project.online_enabled=r.remote!=0;
        c.assistance=r.route;c.solver.backend=r.backend;c.gravity={};
        c.wave=r.wave;c.budget_bytes=std::uint64_t(r.budget_mib)<<20;
        shape.contact.enabled=true;
        // Resolve the entire overlap at first impact, including opposing dashes.
        shape.contact.correction=1.;shape.contact.passes=2;
        ph::Scene v;
        auto add=[&](V pos,V half,bool wall){
            ph::Body b{};
            auto id=v.size()+1;
            b.sphere={id,{pos,{},wall?0.:1/mass},radius,{}};
            auto& g=shape.shapes[id];
            g.shape=wall?adv::Shape::Box:adv::Shape::Capsule;
            g.segment=.55;
            if(wall)g.half=half;
            auto& surface=shape.contact.surfaces[id];
            surface.layer=wall?2:1;surface.mask=wall?1:3;
            v.push_back(b);
        };
        for(int d:{-1,1})add({d*r.spacing*.5,0,0},{},false);
        for(int d:{-1,1})add({d*8.25,0,0},{.25,2,6},true);
        double depth=r.dimension==Dimension::TwoPointFiveD?1.1:5;
        for(int d:{-1,1})add({0,0,d*(depth+.25)},{8,2,.25},true);
        require(world.open(c,std::move(v),k)&&world.configure_solver(shape));
        auto s=std::make_shared<State>();
        s->bins=r.prior;
        require(s->match.reset(r.size,r.health));
        for(unsigned t:{1u,2u})require(add_preview_moves(s->match,t));
        refresh(*s,r,world);now=s;
    }
    void tick(State& s,Tick n,Inputs pads){
        auto& f=s.out.fighter;
        auto& z=s.status;
        if(rules.delay)std::swap(pads,s.delay[(n-1)%rules.delay]);
        auto bodies=world.bodies();
        std::array<Pad,2> in{};
        std::array<Plan,2> ai{};
        unsigned edge[2]{},context[2]{};
        bool bot[2]{};
        double gap=distance(f[0].position,f[1].position);
        for(unsigned i=0;i<2;++i){
            auto& a=f[i];
            a.parried=a.escaped=a.released=false;a.hit={};
            bot[i]=a.owner==cpu;
            context[i]=i*4+unsigned(gap>1.55)*2+unsigned(f[1-i].move!=0);
            if(bot[i]){
                ai[i]=plan(s,i,context[i]);
                bool assisted=rules.route!=Route::Native;
                if(assisted){
                    ++s.out.decisions;
                    if(ai[i].informed)++s.out.predictions;else ++s.out.fallbacks;
                }
                in[i]=assisted?ai[i].local:ai[i].native;
                if(rules.route==Route::Hybrid&&!(in[i].buttons&block))
                    in[i].buttons|=ai[i].native.buttons;
            }else in[i]=pads[a.owner];
            edge[i]=in[i].buttons&~z[i].previous;
            z[i].previous=in[i].buttons;
        }
        for(unsigned i=0;i<2;++i){
            if(bot[i]&&rules.route!=Route::Native&&!bot[1-i]){
                observe(s.bins[context[i]],(in[1-i].buttons&attack)!=0);
                ++s.out.observations;
            }
            auto& t=z[i];
            if(t.locked())continue;
            if((edge[i]&parry)&&!s.match.attacking(i+1))t.window=5;
            t.reaction=t.window?Reaction::Parrying:
                (in[i].buttons&block)&&!s.match.attacking(i+1)?Reaction::Blocking:Reaction::Free;
        }
        auto lock=[&](unsigned i,Reaction reaction,unsigned duration){
            auto& t=z[i];t.reaction=reaction;t.left=duration;t.window=0;
            require(s.match.interrupt(i+1));
        };
        if(!z[0].locked()&&!z[1].locked()&&gap<=1.02&&
           !s.match.attacking(1)&&!s.match.attacking(2)){
            bool a=edge[0]&grab,b=edge[1]&grab;
            if(a&&b){
                for(unsigned i=0;i<2;++i){lock(i,Reaction::Recovery,4);f[i].escaped=true;}
            }else if(a||b){
                unsigned i=a?0:1;
                if(z[1-i].window){lock(i,Reaction::Stunned,8);f[1-i].parried=true;}
                else {lock(i,Reaction::Holding,10);lock(1-i,Reaction::Grappled,10);}
            }
        }
        for(unsigned i=0;i<2;++i)if(z[i].reaction==Reaction::Grappled){
            if(z[i].left>=5&&(edge[i]&grab)){
                for(unsigned j=0;j<2;++j){lock(j,Reaction::Recovery,4);f[j].escaped=true;}
            }else if(z[i].left==1){
                lock(i,Reaction::Down,16);lock(1-i,Reaction::Recovery,7);f[i].released=true;
                auto p=f[i].position,q=f[1-i].position;
                double k=5/std::max(.01,gap);
                z[i].kick={(p.x-q.x)*k,0,(p.z-q.z)*k};
            }
        }
        for(unsigned i=0;i<2;++i){
            auto& t=z[i];V push=t.kick;t.kick={};
            auto force=[&](Pad p){
                if(t.locked()||t.reaction==Reaction::Blocking)p={};
                auto u=drive(p,bodies[i],rules.dimension);
                u.x+=push.x*mass*120;u.z+=push.z*mass*120;return u;
            };
            require(world.set_force(i+1,force(bot[i]?ai[i].native:in[i])));
            if(bot[i]&&rules.route!=Route::Native&&ai[i].informed){
                auto proposed=force(ai[i].local);
                require(world.suggest(i+1,[&](ph::Studio,ph::Profile profile,Tick tick,const ph::Body& b){
                    require(profile==ph::Profile::Fighting&&tick==n-1&&b.sphere.id==i+1);
                    return proposed;
                }));
            }
        }
        // ceil(t * 1e9 / 120) differences. This repeats without accumulating drift.
        require(world.advance(n,n%3==1?8333334:8333333)&&world.stats().ticks==n);
        bodies=world.bodies();
        std::array<scene2d::Bounds,2> positions{};
        for(unsigned i=0;i<2;++i){
            auto p=bodies[i].sphere.body.position;
            positions[i]={p.x-radius,0,2*radius,1.74};
            require(s.match.guard(i+1,z[i].reaction==Reaction::Blocking));
        }
        s.facing.update(positions);
        // Gate the legacy hit resolver with a swept sphere against the opposing
        // capsule. Project along the line of attack so a side-step affects reach.
        auto p=bodies[0].sphere.body.position,q=bodies[1].sphere.body.position;
        gap=distance(p,q);
        require(gap>.001);
        std::array<scene2d::Bounds,2> projection{{{0,0,.64,1.74},{gap,0,.64,1.74}}};
        HitboxWorld hits;
        require(build_fighter_hitboxes(projection,.72,hits));
        unsigned members[2]={f[0].member,f[1].member};
        for(unsigned i=0;i<2&&s.match.roster().round().state()==RoundState::Fighting;++i){
            unsigned j=1-i;
            if(members[i]!=s.match.roster().round().active(i+1))continue;
            auto a=bodies[i].sphere.body.position,b=bodies[j].sphere.body.position;
            auto cast=adv::contact::query(bodies,shape,a,
                {(b.x-a.x)*.96/gap,0,(b.z-a.z)*.96/gap},.08,1,i+1);
            bool contact=cast&&cast->id==j+1&&gap<1.36;
            if(!s.match.attacking(i+1))s.connected[i]=false;
            if(contact&&!s.connected[i]&&s.match.striking(i+1)&&z[j].window){
                lock(i,Reaction::Stunned,9);f[j].parried=true;z[j].window=0;
            }
            input::GamepadState pad{};
            pad.connected=true;
            if(!z[i].locked()&&z[i].reaction==Reaction::Free){
                pad.buttons=in[i].buttons&(attack|15u);pad.lx=in[i].x*.001;
            }
            require(s.match.tick(i+1,n,facing_relative(pad,s.facing.faces_left(i+1)),
                                 hits,contact?2*i+1:0,2*j+2,100));
            f[i].hit=s.match.last_hit(i+1);
            if(f[i].hit.landed)s.connected[i]=true;
            if(f[i].hit.knocked_out){z[j]={};s.connected[j]=false;}
            else if(f[i].hit.landed){
                double k=(z[j].reaction==Reaction::Blocking?.6:2.8)/gap;
                z[j].kick={(b.x-a.x)*k,0,(b.z-a.z)*k};
            }
        }
        refresh(s,rules,world);
        for(auto& t:z){
            if(t.window)--t.window;
            if(t.left&&!--t.left){
                if(t.reaction==Reaction::Down){t.reaction=Reaction::Recovery;t.left=6;}
                else t.reaction=Reaction::Free;
            }
        }
    }
    bool advance(Tick n,const Inputs& raw){
        if(!now||now->out.round!=RoundState::Fighting||!n||n-1!=now->out.tick)return false;
        for(unsigned i=0;i<seats;++i)
            if(!valid(raw[i])||(i>=rules.local+rules.remote&&raw[i]!=Pad{}))return false;
        auto record=std::make_shared<Entry>();
        record->before=now;record->raw=raw;record->checkpoint=world.checkpoint();
        require(!record->checkpoint.empty());
        auto next=std::make_shared<State>(*now);
        try{tick(*next,n,raw);}
        catch(...){
            if(!world.recover(record->checkpoint,kernel))now.reset();
            return false;
        }
        log[(n-1)%history]=std::move(record);now=std::move(next);
        count=std::min(history,count+1);
        return true;
    }
};
Session::Session()=default;
Session::~Session()=default;
bool Session::start(const Rules& r,ph::Kernel k)try{
    auto v=std::make_unique<Impl>();v->init(r,k);p.swap(v);return true;
}catch(...){return false;}
bool Session::step(Tick n,const Inputs& input)try{return p&&p->advance(n,input);}catch(...){return false;}
bool Session::correct(Tick n,unsigned slot,Pad changed)try{
    if(!p||!p->now||!n||!valid(changed)||slot<p->rules.local||
       slot>=p->rules.local+p->rules.remote)return false;
    Tick end=p->now->out.tick;
    if(n>end||end-n>=p->count)return false;
    auto& e=p->log[(n-1)%history];
    if(e->raw[slot]==changed)return true;
    // Replay in isolation. Only the corrected timeline can replace the live one.
    auto v=std::make_unique<Impl>();v->rules=p->rules;v->shape=p->shape;
    v->kernel=p->kernel;v->now=e->before;v->log=p->log;
    v->count=p->count-unsigned(end-n+1);
    if(!v->world.recover(e->checkpoint,v->kernel))return false;
    for(Tick i=n;;++i){
        auto pads=p->log[(i-1)%history]->raw;
        if(i==n)pads[slot]=changed;
        if(!v->advance(i,pads))return false;
        if(i==end||v->now->out.round!=RoundState::Fighting)break;
    }
    p.swap(v);return true;
}catch(...){return false;}
Frame Session::frame()const{return p&&p->now?p->now->out:Frame{};}
std::string Session::physics_checkpoint()const{return p&&p->now?p->world.checkpoint():std::string{};}
std::string Session::project()const{return p&&p->now?p->world.project_v9():std::string{};}
unsigned Session::retained()const{return p&&p->now?p->count:0;}
std::array<Rules::Prior,8> Session::learning()const{return p&&p->now?p->now->bins:Rules{}.prior;}
}

namespace mtb::fighting::v50 {
int run_cli(std::string_view route,std::string_view backend,std::string_view dim,unsigned ticks){
    Rules r;
    if(route=="native")r.route=Route::Native;
    else if(route=="ai")r.route=Route::LocalAI;
    else if(route=="hybrid")r.route=Route::Hybrid;
    else return 2;
    if(backend=="v1")r.backend=Backend::V1;
    else if(backend=="pro")r.backend=Backend::V2Pro;
    else if(backend=="evolution")r.backend=Backend::V3Evolution;
    else return 2;
    if(dim=="2d")r.dimension=Dimension::TwoD;
    else if(dim=="2.5d")r.dimension=Dimension::TwoPointFiveD;
    else if(dim=="3d")r.dimension=Dimension::ThreeD;
    else return 2;
    if(!ticks||ticks>72000)return 2;
    Session s;
    if(!s.start(r))return 3;
    unsigned hits=0;
    for(unsigned t=1;t<=ticks&&s.frame().round==RoundState::Fighting;++t){
        auto a=s.frame().fighter;
        Inputs u{};
        double dx=a[1].position.x-a[0].position.x;
        u[0].x=std::abs(dx)>1.05?sign(dx)*780:0;
        if(t%27==1)u[0].buttons=attack;
        if(!s.step(t,u))return 4;
        for(auto& actor:s.frame().fighter)hits+=actor.hit.landed;
    }
    auto f=s.frame();
    std::cout<<"fight50 "<<route<<" "<<backend<<" "<<dim<<" ticks="<<f.tick
        <<" hits="<<hits<<" hp="<<f.fighter[0].hp<<","<<f.fighter[1].hp
        <<" observations="<<f.observations<<" predictions="<<f.predictions
        <<" fallbacks="<<f.fallbacks<<"\n";
    return f.tick&&(f.tick==ticks||f.round!=RoundState::Fighting)&&
        (r.route==Route::Native||f.observations==f.tick)?0:5;
}
}
