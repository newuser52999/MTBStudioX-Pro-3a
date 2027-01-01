#pragma once
#include "game_ai_live.hpp"
#include "mtbx45.hpp"
namespace mtb::hybrid {
// For an AI-owned dynamic body on the XY plane. The caller owns the clock.
// One fixed step per command. Existing MTBX rejects stale or native-mode advice.
inline bool steer_mtbx(physics45::Runtime& runtime,std::uint64_t id,AgentGoal goal,
                       PlayerActions& output) {
    PlayerActions pending{};
    const bool accepted=runtime.suggest(id,[&](physics45::Studio studio,physics45::Profile profile,
        std::uint64_t,const physics45::Body& body)->std::optional<physics45::Vec>{
        if(studio!=physics45::Studio::Game)return {};
        const auto& b=body.sphere.body;
        if(!(b.inverseMass>0))return {};
        constexpr double dt=physics45::Runtime::step;
        AgentState next{b.position.x,b.position.y};
        if(!advance_agent(profile,next,goal,dt))return {};
        pending=next.action;
        // Convert the proposed displacement to a velocity correction.
        // Only MTBX integrates the real body. Preserve the out-of-plane force.
        const double vx=((next.x-b.position.x)+next.rx)/dt;
        const double vy=((next.y-b.position.y)+next.ry)/dt;
        return physics45::Vec{(vx-b.velocity.x)/(dt*b.inverseMass),
                              (vy-b.velocity.y)/(dt*b.inverseMass),body.sphere.force.z};
    });
    if(accepted)output=pending;
    return accepted;
}
}
