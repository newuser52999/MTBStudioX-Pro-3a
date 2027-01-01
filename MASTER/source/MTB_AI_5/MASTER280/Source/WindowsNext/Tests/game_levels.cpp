#include "game_ai_levels.hpp"
#include <iostream>
using namespace mtb;
int main(){
 for(int run=0;run<10;run++){
    survival::SurvivalPlay hall;
    hybrid::HallRoute route;
    int n=0;
    while(n++<1800&&!hall.won())if(!route.step(hall))break;
    if(!hall.won()||hall.deaths()||!hall.door_open()||hall.physics_fallbacks()){
      std::cerr<<"hall failed "<<route.waypoint<<" "<<hall.player().x<<" "<<hall.player().y<<" "<<hall.deaths()<<"\n";return 1;
    }
    stage::StagePlay ledge;
    if(!ledge.reset())return 2;
    hybrid::LedgeRoute jumps;
    int i=0;
    while(i++<1800&&!ledge.won())if(!jumps.step(ledge))return 3;
    if(!ledge.won()||ledge.deaths()||ledge.checkpoint()!=stage::StagePlay::checkpoint_id){
      std::cerr<<"ledge failed "<<jumps.obstacle<<" "<<ledge.player().x<<" "<<ledge.player().y<<" "<<ledge.deaths()<<"\n";return 4;
    }
    std::cout<<"run "<<run+1<<" hall "<<n-1<<" ticks ledge "<<i-1<<" ticks, deaths 0\n";
 }
}
