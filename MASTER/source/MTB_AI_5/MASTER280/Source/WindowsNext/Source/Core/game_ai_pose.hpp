#pragma once
#include "game_ai_live.hpp"
#include "mtbx/character/game_ai.hpp"
namespace mtb::hybrid {
// One matcher per actor, one shared read-only database. XY stage maps to XZ.
// Use measured displacement, so blocked actors do not play a running pose.
inline mtbx::character::MotionMatchStep match_agent(
    mtbx::character::MotionMatcher& matcher, const mtbx::character::MotionFeatures& current,
    const AgentState& before,const AgentState& after,double dt,double units_per_metre,
    mtbx::character::game_ai::Facing forward) {
    using namespace mtbx::character;
    if(!(dt>0 && dt<=.1 && units_per_metre>0 && std::isfinite(units_per_metre)))return {};
    const double dx=((after.x-before.x)+(after.rx-before.rx))/dt/units_per_metre;
    const double dz=((after.y-before.y)+(after.ry-before.ry))/dt/units_per_metre;
    if(!std::isfinite(dx)||!std::isfinite(dz)||std::abs(dx)>4096||std::abs(dz)>4096)return {};
    auto axis=[](double offset){
        const double cell=std::floor(offset/1024);
        return game_ai::Axis{static_cast<std::int64_t>(cell),offset-cell*1024};
    };
    std::array<game_ai::Waypoint,3> path{};
    for(std::size_t k=0;k<path.size();++k){
        const double t=motion_trajectory_seconds*static_cast<double>(k+1)/3;
        path[k]={{axis(dx*t),axis(dz*t)},forward};
    }
    const auto q=game_ai::query(current,{},forward,path);
    if(!q)return {};
    return matcher.update(static_cast<float>(dt),*q);
}
}
