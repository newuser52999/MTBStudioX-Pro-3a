#include "game_ai_live.hpp"
#include "transport_transit.hpp"
#include "fighting_dynamic_hitboxes.hpp"
#include "fighting_preview_moves.hpp"
#include <iostream>
using namespace mtb;
using namespace mtb::hybrid;
using E=sim_make::EngineId;
#define REQUIRE(x) do{if(!(x)){std::cerr<<"failed "<<__LINE__<<"\n";return 1;}}while(false)
int main(){
 constexpr double dt=1./120;
 fighting::MatchRuntime match;
 REQUIRE(match.reset(fighting::TeamSize::Solo,200));
 REQUIRE(fighting::add_preview_moves(match,2));
 std::array<scene2d::Bounds,2> pos{{{60,0,40,100},{540,0,40,100}}};
 std::array<input::GamepadState,2> pads{};
 pads[0].connected=pads[1].connected=true;
 bool ko=false;
 for(unsigned frame=1;frame<600&&!ko;frame++){
    AgentState npc{pos[1].x,0};
    REQUIRE(advance_agent(E::Fighting,npc,{pos[0].x,0},.01));
    pads[1].lx=npc.action.move_x;
    pads[1].buttons=npc.action.primary&&frame%30==1?0x1000u:0u;
    REQUIRE(fighting::move_fighters(pos,pads,640,180,.01));
    fighting::HitboxWorld boxes;
    REQUIRE(fighting::build_fighter_hitboxes(pos,60,boxes));
    REQUIRE(match.tick(1,frame,pads[0],boxes,1,4,100));
    REQUIRE(match.tick(2,frame,pads[1],boxes,3,2,100));
    ko=match.last_hit(2).knocked_out;
 }
 REQUIRE(ko);
 std::cout<<"PASS Fighting approach and KO against stationary pad\n";
 transport::TransportWorld city;
 transport::TransitScheduler lines;
 REQUIRE(city.add_node({1,0,0})&&city.add_node({2,100,0})&&city.add_node({3,100,100}));
 REQUIRE(city.add_road({1,1,2,100,40})&&city.add_road({2,2,3,100,40}));
 REQUIRE(lines.add_line(city,{1,1,3,60,0,40,10,false}));
 AgentState driver{-100,0};
 bool arrived=false;
 for(int i=0;i<1200&&!arrived;i++){
    if(!lines.departures()){
        REQUIRE(advance_agent(E::TransportTycoon,driver,{0,0},dt));
        if(driver.action.interact) REQUIRE(lines.set_enabled(1,true));
    }
    REQUIRE(lines.advance_frame(city,dt));
    for(auto& v:city.vehicles())if(!v.active && v.x==100 && v.y==100)arrived=true;
 }
 REQUIRE(arrived&&lines.departures()==1);
 std::cout<<"PASS SIM MAKE one dispatch and arrival via two roads\n";
 AgentState racer{};
 unsigned brakes=0;
 for(AgentGoal gate: {AgentGoal{500,0},AgentGoal{500,400},AgentGoal{0,400},AgentGoal{0,0}}){
    for(int i=0;i<600;i++){
        gate.obstacle=i<15;
        REQUIRE(advance_agent(E::Racing,racer,gate,dt));
        if(gate.obstacle)REQUIRE(racer.action.secondary);
        brakes+=racer.action.secondary;
        if(racer.x==gate.x&&racer.y==gate.y)break;
    }
    REQUIRE(racer.x==gate.x&&racer.y==gate.y);
 }
 REQUIRE(brakes>=60);
 std::cout<<"PASS Racing four waypoint steering loop with braking requests\n";
 AgentState bot{};
 REQUIRE(advance_agent(E::FPS,bot,{200,0,false},dt)&&!bot.action.primary);
 REQUIRE(advance_agent(E::FPS,bot,{200,0,true},dt)&&bot.action.primary);
 stage::InteractiveStage stage;
 stage::InteractiveObject projectile;
 projectile.visual.id=1;projectile.kind=mtb::stage::ObjectKind::Pickup;
 projectile.previous_x=bot.x;projectile.previous_y=bot.y;
 projectile.visual.bounds={bot.x+bot.action.look_x*220,bot.y+bot.action.look_y*220,4,4};
 projectile.impact_damage=40;
 REQUIRE(stage.add(projectile));
 for(unsigned j:{2,3}){
    mtb::stage::InteractiveObject box;box.visual.id=j;box.visual.bounds={j==2?190.:90.,0,10,10};
    box.kind=mtb::stage::ObjectKind::Destructible;box.health=100;
    REQUIRE(stage.add(box));
 }
 REQUIRE(stage.set_motion(1,1000,0)&&stage.resolve_projectile_impacts()==1);
 REQUIRE(stage.find(3)->health==60&&stage.find(2)->health==100);
 std::cout<<"PASS FPS visibility gate and first swept 2D projectile impact\n";
}
