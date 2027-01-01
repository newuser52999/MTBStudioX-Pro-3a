// © 2026 MTBSTUDIOX
#include "fight.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace mtb::fighting;
using namespace mtb::fighting::v50;
#define OK(expr) do { if(!(expr))throw std::runtime_error(std::string(#expr)+" line "+std::to_string(__LINE__)); }while(false)
namespace {
unsigned calls=0;
bool ranges(const double* lo,const double* hi,unsigned* out,unsigned n,unsigned width){
    ++calls;
    if(width==64){out[0]=n+1;return true;}
    if(width!=32)return false;
    for(unsigned i=0;i<n;++i){
        unsigned j=i+1;
        while(j<n&&lo[j]<=hi[i])++j;
        out[i]=j;
    }
    return true;
}
Rules duel(){
    Rules r;r.local=2;r.owner[1].fill(1);return r;
}
Frame play(Session& s,Pad a={},Pad b={}){
    Inputs x{};x[0]=a;x[1]=b;
    OK(s.step(s.frame().tick+1,x));return s.frame();
}
void equal(const Session& a,const Session& b){
    OK(a.physics_checkpoint()==b.physics_checkpoint());
    auto x=a.frame(),y=b.frame();
    OK(x.tick==y.tick&&x.round==y.round&&x.observations==y.observations&&
       x.predictions==y.predictions&&x.fallbacks==y.fallbacks&&x.decisions==y.decisions);
    for(unsigned i=0;i<2;++i){
        auto u=x.fighter[i],v=y.fighter[i];
        OK(u.hp==v.hp&&u.member==v.member&&u.owner==v.owner&&u.move==v.move&&
           u.animation.state==v.animation.state&&u.hit.damage==v.hit.damage&&
           u.reaction==v.reaction&&u.parried==v.parried&&u.escaped==v.escaped&&u.released==v.released);
    }
    for(unsigned i=0;i<8;++i){
        auto u=a.learning()[i],v=b.learning()[i];
        OK(u.attacked==v.attacked&&u.observed==v.observed);
    }
}
void check(int n){
    Session s,t; Rules r=duel();
    Pad jab{0,0,attack},guard{0,0,block},counter{0,0,parry},hold{0,0,grab};
    auto open=[&]{OK(s.start(r));};
    auto steps=[&](int k,Pad a=Pad{},Pad b=Pad{}){
        for(int i=0;i<k;++i)play(s,a,b);
        return s.frame();
    };
    switch(n){
    case 1:{
        open();ph::Runtime q;OK(q.recover(s.physics_checkpoint()));
        OK(q.config().project.engine==ph::Profile::Fighting&&q.bodies().size()==6);
        OK(q.solver_state()->options.contact.enabled);break;}
    case 2:{
        open();OK(s.project().starts_with("MTBHYBRID 9\n"));
        ph::Runtime q;OK(q.recover(s.physics_checkpoint()));OK(q.project_v9()==s.project());break;}
    case 3:{
        open();steps(5,jab);auto before=s.physics_checkpoint();
        r.spacing=NAN;OK(!s.start(r)&&before==s.physics_checkpoint()&&s.frame().fighter[1].hp==900);break;}
    case 4:{
        r.health=0;OK(!s.start(r));r=duel();r.size=TeamSize(2);OK(!s.start(r));
        r=duel();r.dimension=Dimension(3);OK(!s.start(r));r=duel();r.route=Route(9);OK(!s.start(r));
        r=duel();r.backend=Backend(4);OK(!s.start(r));r=duel();r.wave=16;OK(!s.start(r));break;}
    case 5:{
        r.local=5;OK(!s.start(r));r.local=4;r.remote=6;OK(!s.start(r));
        r.remote=5;open();r.owner[1][0]=0;OK(!s.start(r));r.owner[1][0]=10;OK(!s.start(r));break;}
    case 6:{
        open();auto f=s.frame();OK(f.round==RoundState::Fighting&&f.fighter[1].hp==1000);
        OK(f.fighter[0].member==0&&f.fighter[1].owner==1);break;}
    case 7:case 8:{
        r.size=n==7?TeamSize::Trio:TeamSize::Six;r.health=100;open();
        for(unsigned i=0;i<unsigned(r.size);++i){
            if(i)steps(16);
            auto f=steps(4,jab);
            OK(f.fighter[0].hit.knocked_out&&f.fighter[1].member==i+1);
            if(i+1<unsigned(r.size))OK(f.fighter[1].hp==100&&f.round==RoundState::Fighting);
        }
        OK(s.frame().round==RoundState::TeamOneWins);break;}
    case 9:{
        r.size=TeamSize::Trio;r.local=4;r.owner[1][1]=3;r.health=100;open();
        OK(steps(4,jab).fighter[1].owner==3);
        Inputs x{};x[3]=jab;OK(s.step(5,x)&&s.frame().fighter[1].move==1);break;}
    case 10:{
        open();steps(40,jab);open();OK(t.start(r));equal(s,t);OK(!s.retained());break;}
    case 11:{
        open();steps(120);OK(s.frame().tick==120&&s.frame().phase==0);
        ph::Runtime u;OK(u.recover(s.physics_checkpoint())&&u.stats().ticks==120&&u.stats().frame==120);break;}
    case 12:{
        open();OK(!s.step(0,{})&&!s.step(2,{}));play(s);auto b=s.physics_checkpoint();
        OK(!s.step(1,{})&&b==s.physics_checkpoint());break;}
    case 13:{
        open();Inputs u{};u[0].x=-1001;OK(!s.step(1,u));u[0].x=0;u[0].buttons=3;
        OK(!s.step(1,u));u={};u[2]=jab;OK(!s.step(1,u)&&!s.retained());break;}
    case 14:{
        r.delay=8;open();play(s,jab);OK(!steps(7).fighter[0].move);
        OK(play(s).fighter[0].move==1);r.delay=9;OK(!s.start(r));break;}
    case 15:{
        open();unsigned hits=0;
        for(int i=0;i<75;++i)hits+=play(s,jab).fighter[0].hit.landed;
        OK(hits==1&&s.frame().fighter[1].hp==900);break;}
    case 16:case 17:case 18:{
        r.backend=Backend(n-16);open();steps(12,jab);
        ph::Runtime u;OK(u.recover(s.physics_checkpoint())&&u.config().solver.backend==r.backend);
        OK(s.frame().fighter[1].position.x>.56);break;}
    case 19:{
        open();bool contact=false;
        for(int i=0;i<60;i++){
            auto f=play(s,{1000},{-1000});contact|=f.contacts!=0;
            if(f.fighter[1].position.x-f.fighter[0].position.x<=.638)std::cerr<<"pair separation "<<f.fighter[1].position.x-f.fighter[0].position.x<<" tick "<<i+1<<"\n";
            OK(f.fighter[1].position.x-f.fighter[0].position.x>.638);
        }OK(contact);break;}
    case 20:{
        open();steps(23,{400});auto b=s.physics_checkpoint();ph::Runtime u;
        OK(u.recover(b)&&u.checkpoint()==b);OK(u.advance(24,8333333));break;}
    case 21:case 22:case 23:{
        r.dimension=Dimension(n-21);open();auto f=steps(120,{0,1000});
        double z=f.fighter[0].position.z;
        if(n==21)OK(z==0);else if(n==22)OK(z>.6&&z<.79);else OK(z>3.);
        break;}
    case 24:{
        open();auto f=steps(400,{-1000},{1000});
        OK(f.fighter[0].position.x>=-7.69&&f.fighter[1].position.x<=7.69&&f.fighter[1].position.x>7);break;}
    case 25:{
        r.dimension=Dimension::ThreeD;open();steps(55,{0,1000});auto f=steps(10,jab);
        OK(f.fighter[1].hp==1000&&f.fighter[0].position.z>1);break;}
    case 26:{
        open();OK(steps(3,jab).fighter[0].animation.attack_active);
        OK(play(s).fighter[0].hit.damage==100);OK(!steps(16).fighter[0].animation.attack_active);break;}
    case 27:{
        open();play(s,{0,0,2});play(s,{0,0,10});auto f=play(s,{0,0,8|attack});
        OK(f.fighter[0].move==2);OK(steps(8).fighter[0].hit.damage==180);break;}
    case 28:{
        open();auto f=steps(4,jab,guard);
        OK(f.fighter[0].hit.damage==25&&f.fighter[1].hp==975);break;}
    case 29:{
        open();auto f=steps(4,jab,counter);
        OK(f.fighter[1].hp==1000&&f.fighter[1].parried&&f.fighter[0].reaction==Reaction::Stunned);break;}
    case 30:{
        r.spacing=.88;open();OK(play(s,hold).fighter[1].reaction==Reaction::Grappled);
        auto f=steps(9);OK(f.fighter[1].released&&f.fighter[1].velocity.x>4);
        OK(steps(15).fighter[1].reaction==Reaction::Down);
        OK(play(s).fighter[1].reaction==Reaction::Recovery);
        OK(steps(6).fighter[1].reaction==Reaction::Free);break;}
    case 31:{
        for(unsigned i=0;i<9;++i){
            r.local=4;r.remote=5;r.owner[0].fill(i);r.owner[1].fill(cpu);open();
            Inputs x{};x[i]=jab;OK(s.step(1,x)&&s.frame().fighter[0].move==1);
        }break;}
    case 32:{
        r.local=1;r.remote=1;open();OK(t.start(r));
        for(int i=1;i<=30;++i){play(s);play(t,{},i==3?jab:Pad{});}
        OK(s.correct(3,1,jab));equal(s,t);OK(s.correct(3,1,jab));equal(s,t);break;}
    case 33:{
        r.local=1;r.remote=1;open();steps(65);OK(s.retained()==32);
        OK(!s.correct(33,1,jab)&&!s.correct(66,1,jab)&&!s.correct(50,0,jab));
        OK(s.correct(34,1,jab)&&s.frame().fighter[0].hp==900);break;}
    case 34:{
        r.spacing=.8;open();play(s,hold);
        auto f=play(s,{},hold);OK(f.fighter[0].escaped&&f.fighter[1].escaped);
        OK(steps(12).fighter[1].reaction==Reaction::Free);break;}
    case 35:{
        r.remote=1;r.local=1;r.delay=6;open();OK(t.start(r));
        for(int i=1;i<=300;++i){
            Pad p{i%13*51,0,i%41==0?attack:0u};
            play(s,{},i%12==0?Pad{}:p);play(t,{},p);
            if(i%12==0)OK(s.correct(i,1,p));
            equal(s,t);
        }break;}
    case 36:case 37:case 38:{
        r=Rules{};r.route=Route(n-36);open();auto f=steps(45,jab);
        if(n==36)OK(!f.observations&&!f.predictions&&!f.decisions);
        else OK(f.observations==45&&f.predictions&&f.fallbacks&&f.predictions+f.fallbacks==45);
        if(n==38){
            r.route=Route::LocalAI;OK(t.start(r));
            for(int i=0;i<45;++i)play(t,jab);
            OK(f.fighter[1].position.x!=t.frame().fighter[1].position.x);
        }break;}
    case 39:{
        r=Rules{};r.route=Route::LocalAI;r.prior[4]={4096,4096};open();
        auto f=play(s);OK(f.predictions==1&&s.learning()[4].observed==2049);
        OK(r.prior[4].observed==4096);r.prior[0]={1,0};OK(!s.start(r));break;}
    case 40:{
        r=Rules{};r.remote=1;r.owner[0].fill(1);r.route=Route::Hybrid;open();OK(t.start(r));
        for(int i=0;i<28;++i){play(s);play(t,{},i<5?jab:Pad{});}
        for(unsigned i=1;i<=5;++i)OK(s.correct(i,1,jab));
        equal(s,t);OK(s.frame().observations==28);break;}
    case 41:{
        r.budget_mib=3;OK(!s.start(r));r.budget_mib=32769;OK(!s.start(r));r.budget_mib=4;open();
        steps(70);OK(s.retained()==32&&s.physics_checkpoint().size()<16384);break;}
    case 42:case 43:{
        OK(t.start(r));r.wave=n==42?32:64;OK(s.start(r,ranges));
        for(int i=0;i<60;++i){
            auto a=play(s,{900},{-900}),b=play(t,{900},{-900});
            OK(a.fighter[0].position.x==b.fighter[0].position.x&&a.contacts==b.contacts);
        }OK(calls>0);break;}
    case 44:{
        r.health=1000000;r.dimension=Dimension::ThreeD;open();
        for(int i=0;i<12000;++i){
            Pad a{(i/180%2?1:-1)*800,(i/200%2?1:-1)*650,i%27==1?attack:0u};
            auto f=play(s,a,{-a.x,-a.depth});
            for(auto& b:f.fighter)OK(std::abs(b.position.x)<8&&std::abs(b.position.z)<5);
        }OK(s.retained()==32&&s.frame().phase==0);break;}
    case 45:{
        open();steps(4);auto b=s.physics_checkpoint();ph::Runtime w;OK(w.recover(b));
        for(auto index:{0u,20u,80u}){auto d=b;d.at(index)^=1;OK(!w.recover(d)&&w.checkpoint()==b);}
        OK(!w.recover(b.substr(1))&&w.checkpoint()==b);break;}
    case 46:{
        open();steps(7,{},counter);auto f=steps(4,jab,counter);
        OK(f.fighter[1].hp==900&&!f.fighter[1].parried);
        OK(!play(s,{},{}).fighter[1].parried);OK(!play(s,{},counter).fighter[1].parried);break;}
    case 47:{
        open();steps(4,jab,counter);auto f=steps(6,jab);
        OK(!f.fighter[0].move&&f.fighter[1].hp==1000);
        OK(steps(4).fighter[0].reaction==Reaction::Free);break;}
    case 48:{
        r.health=100;open();auto f=steps(4,{},jab);
        OK(f.round==RoundState::TeamTwoWins&&f.fighter[0].reaction==Reaction::Out);
        OK(!s.step(5,{})&&s.frame().tick==4);break;}
    case 49:{
        for(int a=0;a<3;++a)for(int b=0;b<3;++b)for(int d=0;d<3;++d){
            r=Rules{};r.route=Route(a);r.backend=Backend(b);r.dimension=Dimension(d);
            open();OK(t.start(r));
            for(int i=0;i<80;++i){
                Pad u{400,d*200,i%27==0?attack:0u};play(s,u);play(t,u);
            }equal(s,t);OK(s.frame().tick==80);
        }break;}
    default:throw std::runtime_error("unknown test");
    }
}
}
int main(int argc,char** argv)try{
    if(argc!=2)return 2;
    int n=std::stoi(argv[1]);auto start=std::chrono::steady_clock::now();
    check(n);
    std::cout<<"Fight V"<<n<<" PASS "<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<<" ms\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
