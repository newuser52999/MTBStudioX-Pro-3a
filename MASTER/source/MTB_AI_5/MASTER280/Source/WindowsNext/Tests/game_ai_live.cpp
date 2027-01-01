#include "hybrid_engine.hpp"
#include "fighting_movement.hpp"
#include "platformer_motion.hpp"
#include <chrono>
#include <iostream>
#include <cassert>
#include <cstdlib>
#include <iomanip>
using namespace mtb;
using namespace mtb::hybrid;
using E=sim_make::EngineId;
#define CHECK(c) do{if(!(c)){std::cerr<<"failed line "<<__LINE__<<"\n";std::exit(2);}}while(false)
int main(int argc,char** argv){
 CHECK(argc==3);
 const auto index=std::stoul(argv[1]);
 const bool active=std::stoi(argv[2])==1;
 const auto id=sim_make::engines.at(index).id;
 HybridEngine host;
 AgentState a;
 CHECK(!host.tick_agent(a,{},.01));
 sim_make::ProjectSetup setup;
 setup.project_name="Live CPU trial";setup.engine=id;
 CHECK(host.create_project(setup));
 const double dt=1./120;
 if(active){
  auto result=host.native_math(1,{1e16,3.5,-1e16});
  CHECK(result.ok && result.values.at(0)==3.5);
  CHECK(!host.tick_agent(a,{NAN,0},dt) && !host.tick_agent(a,{},0));
  AgentGoal seam;
  CHECK(cell_goal({{1,1023.75},{0,0}},{{2,.25},{0,0}},seam) && seam.x==.5);
  CHECK(host.tick_agent(a,{50,0,true,true},dt));
  switch(id){
  case E::Fighting:{
   CHECK(a.action.primary && a.x==0);
   std::array<scene2d::Bounds,2> p{{{0,0,40,100},{500,0,40,100}}};
   std::array<input::GamepadState,2> pads{};
   for(int i=0;i<300;i++){
    AgentState opponent{p[1].x,0};
    CHECK(host.tick_agent(opponent,{0,0},.01));
    pads[1].connected=true;pads[1].lx=opponent.action.move_x;
    CHECK(fighting::move_fighters(p,pads,640,180,.01));
   }
   CHECK(p[1].x>=40 && p[1].x<=70);break;}
  case E::Platformer:{
   platformer::Motion m;m.grounded=true;
   platformer::step(m,{}, {a.action.move_x,a.action.jump,false},dt);
   CHECK(m.vy<0 && m.x>0);break;}
  case E::SurvivalHorror:
   CHECK(a.x>0 && host.tick_agent(a,{30,0},dt) && a.action.interact);
   CHECK(host.tick_agent(a,{400,0,false},dt) && a.action.move_x==0);break;
  case E::TransportTycoon:CHECK(host.tick_agent(a,{1,0},dt)&&a.action.interact);break;
  case E::Racing:CHECK(a.action.secondary && a.x<.5);break;
  case E::FPS:CHECK(a.action.primary && host.tick_agent(a,{20,0,false},dt)&&!a.action.primary);break;
  }
  // Independent exact axial trajectory. Ten widely separated world origins.
  const double speed[]{180,140,110,90,280,160};
  for(int j=-5;j<5;j++){
   double base=1.e9*j;
   AgentState t{base,base};
   for(int k=1;k<=1200;k++){
    CHECK(host.tick_agent(t,{base+10000,base},dt));
    const long double expected=(long double)base+(long double)k*speed[index]/120;
    CHECK(std::abs(((long double)t.x-expected)+t.rx)<1e-9L && t.y==base);
   }
  }
 }
 scene2d::Scene scene;
 CHECK(scene.add({1,{0,0,16,16},.5}));
 std::array<input::GamepadState,4> pad{};
 pad[0].connected=true;
 constexpr int count=240000;
 double hash=0;
 a={};
 auto start=std::chrono::steady_clock::now();
 for(int i=0;i<count;i++){
  pad[0].lx=(i%128-64)/64.;
  CHECK(host.update_inputs(pad));
  const double goal=(i/240)%2?0:500;
  if(active)CHECK(host.tick_agent(a,{goal,id==E::Fighting?0.:goal*.25,true,(i%100)<10},dt));
  CHECK(scene.place(1,a.x,a.y));
  hash+=scene.find(1)->bounds.x+host.routed_inputs()[0].move_x;
 }
 const double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/count;
 CHECK(std::isfinite(hash));
 std::cout<<std::setprecision(17)<<ns<<" "<<hash<<"\n";
}
