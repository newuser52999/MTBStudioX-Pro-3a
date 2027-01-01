#include "game_ai_mtbx.hpp"
#include <iostream>
#include <chrono>
#include <iomanip>
#include <cstdlib>
using namespace mtb::physics45;
using namespace mtb::hybrid;
#define CHECK(c) do{if(!(c)){std::cerr<<"failure "<<__LINE__<<"\n";std::exit(1);}}while(false)
int main(int argc,char** argv){
 CHECK(argc==3);
 auto index=std::stoul(argv[1]);
 const bool live=std::stoi(argv[2])==1;
 Config cfg;cfg.gravity={};cfg.assistance=Assistance::LocalAI;
 cfg.project.engine=mtb::sim_make::engines.at(index).id;
 Body b{};b.sphere={1,{{0,0,0},{0,0,0},1},1,{}};
 Runtime rt;CHECK(rt.open(cfg,{b}));
 PlayerActions out{};
 CHECK(!steer_mtbx(rt,2,{},out) && !steer_mtbx(rt,1,{NAN,0},out));
 constexpr unsigned N=12000;
 std::vector<Vec> tape(N);
 auto run=[&](bool ai,bool record){
  auto start=std::chrono::steady_clock::now();
  for(unsigned i=0;i<N;i++){
   if(ai){
    AgentGoal target{(i/480)%2?0.:300.,0,true,i%300<30};
    CHECK(steer_mtbx(rt,1,target,out));
    if(record)tape[i]=rt.bodies()[0].sphere.force;
   }else CHECK(rt.set_force(1,tape[i]));
   CHECK(rt.advance(i+1,i%3==0?8333334:8333333));
   if(record && i==359)CHECK(rt.bodies()[0].sphere.body.position.x>100);
  }
  return std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/N;
 };
 const auto initial=rt.checkpoint();
 run(true,true);
 CHECK(rt.stats().ticks==N);
 auto end=rt.checkpoint();
 CHECK(rt.recover(initial));
 const auto ns=run(live,false);
 CHECK(rt.checkpoint()==end);
 std::cout<<std::setprecision(12)<<ns<<" "<<rt.stats().ticks<<"\n";
}
