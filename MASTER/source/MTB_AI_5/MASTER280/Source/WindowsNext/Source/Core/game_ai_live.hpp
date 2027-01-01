#pragma once
#include "hybrid_input_router.hpp"
#include "floating_origin.hpp"
#include "../../../packages/character_generation/patch38/include/mtbx/character/game_space.hpp"
#include "shared/hm25.hpp"
#include "mtb/mod01_high_precision.hpp"
#include <limits>

namespace mtb::hybrid {
struct AgentGoal {
    double x{},y{};
    bool visible=true, obstacle=false;
};
struct AgentState {
    double x{},y{},rx{},ry{};
    PlayerActions action{};
};
// Positions are world units. Only advance dedicated NPCs, never player slots.
inline bool advance_agent(sim_make::EngineId id, AgentState& actor, AgentGoal goal,
                          double dt) noexcept {
    using E=sim_make::EngineId;
    if (!(dt>0 && dt<=.1) || !std::isfinite(actor.rx) || !std::isfinite(actor.ry)) return false;
    const double x=hm25::steering_delta(world::relative(goal.x,actor.x),actor.rx,actor.x);
    const double y=hm25::steering_delta(world::relative(goal.y,actor.y),actor.ry,actor.y);
    const double d=hm25::planar_norm(x,y);
    if(!std::isfinite(d))return false;
    PlayerActions a{};
    a.connected=true;
    double speed=0,stop=0;
    switch(id){
    case E::Fighting: speed=180; stop=70; a.primary=goal.visible && d<=95; break;
    case E::Platformer: speed=140; a.jump=goal.obstacle || y < -24; break;
    case E::SurvivalHorror: speed=goal.visible?110:0; stop=35; a.interact=goal.visible && d<=36; break;
    case E::TransportTycoon: speed=90; a.interact=d<=2; break;
    case E::Racing: speed=goal.obstacle?55:280; a.secondary=goal.obstacle || d<40; break;
    case E::FPS: speed=160; stop=110; a.primary=goal.visible && d<=240; break;
    default:return false;
    }
    if (d>0) {
        if(y==0){a.look_x=std::copysign(1.,x);a.look_y=y;}
        else if(x==0){a.look_x=x;a.look_y=std::copysign(1.,y);}
        else if(d<(std::numeric_limits<double>::min)()){
            // A rounded subnormal norm can lose most of its significant bits.
            // Normalize the direction in scaled coordinates, not by that norm.
            const double scale=(std::max)(std::abs(x),std::abs(y));
            const double sx=x/scale, sy=y/scale;
            const double norm=hm25::planar_norm(sx,sy);
            a.look_x=sx/norm; a.look_y=sy/norm;
        } else {a.look_x=x/d; a.look_y=y/d;}
        if(d>stop && speed>0){
            a.move_x=a.look_x; a.move_y=a.look_y;
            if(id==E::Fighting) a.move_y=0;
        }
    }
    const double length=(std::min)(speed*dt,(std::max)(0.,d-stop));
    // Retain fractional steps smaller than world-space double spacing.
    auto nx=math::mod01::two_sum(actor.x,actor.rx+a.move_x*length);
    auto ny=math::mod01::two_sum(actor.y,actor.ry+a.move_y*length);
    if(!std::isfinite(nx.s)||!std::isfinite(ny.s))return false;
    actor={nx.s,ny.s,nx.e,ny.e,a};
    return true;
}
// World cell targets use the same signed boundary rules as motion matching.
inline bool cell_goal(mtbx::character::game_ai::Point origin,
                      mtbx::character::game_ai::Point target,AgentGoal& goal) noexcept {
    const auto x=delta(target.x,origin.x), y=delta(target.z,origin.z);
    if(!x||!y)return false;
    goal.x=*x; goal.y=*y; return true;
}
}
