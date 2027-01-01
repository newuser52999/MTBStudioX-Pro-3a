#pragma once
#include "game_ai_live.hpp"
#include "stage_play.hpp"
#include "survival_play.hpp"
namespace mtb::hybrid {
// Autoplay for the two bundled layouts only. The caller owns the game and
// passes one 60 Hz tick per call. Never write the character pose directly.
struct HallRoute {
    unsigned waypoint=0;
    bool step(survival::SurvivalPlay& level){
        constexpr double dt=1./60;
        if(level.style()!=survival::ControlStyle::Modern)
            return level.update(dt,{0,0,false,false,true});
        // Follow the hall gap, go around the bookcase and approach the lock.
        static constexpr double path[][2]={{5.8,5.65},{8.05,5.65},{8.05,9.9},
            {9.95,9.9},{8.05,9.9},{8.05,6.3},{11.95,4.7},{12.25,4.7},
            {14.1,4.7},{15,2},{18.4,1.7}};
        if(waypoint>=std::size(path))return level.won();
        const auto& p=level.player();
        // One metre is 200 policy units. Stop within 17.5 cm.
        AgentState agent{p.x*200,p.y*200};
        AgentGoal goal{path[waypoint][0]*200,path[waypoint][1]*200};
        if(!advance_agent(sim_make::EngineId::SurvivalHorror,agent,goal,dt))return false;
        const auto& a=agent.action;
        bool use=false;
        if(a.interact){
            if(waypoint==3&&!level.inventory().has_key(survival::SurvivalPlay::key_id))return false;
            use=waypoint==7;
            ++waypoint;
        }
        return level.update(dt,{a.move_x,a.move_y,false,use});
    }
};
struct LedgeRoute {
    unsigned obstacle=0,pause=0;
    bool airborne=false;
    bool step(stage::StagePlay& level){
        const auto& p=level.player();
        static constexpr double launch[]={110,0,366,600};
        if(airborne && p.grounded){airborne=false;pause=20;}
        if(pause){--pause;return level.update(1./60,{});}
        bool jump=obstacle<std::size(launch)&&!airborne&&p.grounded&&p.x>=launch[obstacle];
        AgentState agent{p.x,p.y};
        if(!advance_agent(sim_make::EngineId::Platformer,agent,{level.goal_x()+10,p.y,true,jump},1./60))return false;
        if(agent.action.jump){++obstacle;airborne=true;}
        const auto* crate=level.stage().find(stage::StagePlay::crate_id);
        bool strike=crate&&crate->enabled&&p.x+stage::StagePlay::player_width>=crate->visual.bounds.x-1;
        if(strike)pause=5;
        return level.update(1./60,{agent.action.move_x,agent.action.jump,strike});
    }
};
}
