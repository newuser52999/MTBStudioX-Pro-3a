#include "game_ai_pose.hpp"
#include <iostream>
int main(){
 using namespace mtbx::character;
 using namespace mtb::hybrid;
 LocomotionMotionSet set;
 std::string error;
 if(!build_locomotion_motion_set(mtbx::procgen::generate_humanoid_rig({}).rig,default_locomotion_clips(),60,set,error))return 1;
 for(auto profile:mtb::sim_make::engines){
  MotionMatcher matcher(set.database);
  AgentState actor{1e9,1e9};
  std::size_t frame=0;
  for(int i=0;i<1200;i++){
   auto before=actor;
   if(!advance_agent(profile.id,actor,{1e9+500,1e9},1./120))return 2;
   auto step=match_agent(matcher,set.features.at(frame),before,actor,1./120,100,{1,0});
   if(!step.valid||step.frame>=set.features.size())return 3;
   frame=step.frame;
  }
  std::cout<<profile.display_name<<" 1200 valid motion steps\n";
 }
}
