#include "../Source/Core/mtbx_physics_v10_adapters.hpp"
#include "../Source/Core/stage_physics_basic.hpp"
#include <cstdio>

using namespace mtb::mtbx::v10;
static int failures=0;
#define CHECK(x) do{if(!(x)){++failures;std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);}}while(0)
static bool close(double a,double b,double tol){const bool ok=std::abs(a-b)<=tol;if(!ok)std::fprintf(stderr,"  got %.12g expected %.12g tol %g\n",a,b,tol);return ok;}
static Vec3 pos(const World& w,ParticleId id){Vec3 x,v;w.read(id,x,v);return x;}
static Vec3 vel(const World& w,ParticleId id){Vec3 x,v;w.read(id,x,v);return v;}
static ParticleDesc ball(Vec3 x,Vec3 v={},double w=1,double r=0.25){ParticleDesc d;d.position=x;d.velocity=v;d.inverse_mass=w;d.radius=r;return d;}
static void run(World& w,int n){while(n--)w.step();}
static Config space(){Config c;c.gravity={};c.sleep_steps=0;return c;}

static World scene(std::vector<ParticleId>& ids){
 World w;w.add_plane({0,1,0},0,0.2);
 std::uint64_t seed=12345;
 const auto random=[&seed]{seed=seed*6364136223846793005ull+1442695040888963407ull;return double(seed>>11)/9007199254740992.0;};
 for(int i=0;i<200;++i){
  const double x=random()*4-2,z=random()*4-2,vx=random()-0.5,vz=random()-0.5; // fixed draw order
  auto d=ball({x,0.3+i*0.06,z},{vx,0,vz},1,0.1);
  d.restitution=0.2;ids.push_back(w.add_particle(d));
 }
 for(int i=0;i+2<40;++i){w.add_distance(ids[i],ids[i+1],1e-6,0.22);w.add_bending(ids[i],ids[i+1],ids[i+2],1e-4,0.0);}
 return w;
}

int main(){
 { // free fall: symplectic Euler, x_n = -g h^2 n(n+1)/2, error g h t/2
  Config c;c.sleep_steps=0;World w(c);const auto id=w.add_particle(ball({0,0,0}));
  run(w,120);
  CHECK(close(pos(w,id).y,-9.81*kStep*kStep*120*121/2,1e-9));
  CHECK(close(pos(w,id).y-(-9.81/2),-9.81*kStep/2,1e-9));
 }
 for(const double alpha:{0.0,0.001,0.01}){ // XPBD: static stretch = alpha*m*g
  Config c;c.sleep_steps=0;World w(c);const auto a=w.add_particle(ball({0,0,0},{},0)),b=w.add_particle(ball({0,-1,0},{},0.5));
  w.add_distance(a,b,alpha);run(w,12000);
  CHECK(close(-pos(w,b).y-1.0,alpha*2*9.81,1e-7));
 }
 { // bending holds up the middle of a chain
  double sag[2];
  for(int bend=0;bend<2;++bend){
   World w;std::vector<ParticleId> p;
   for(int i=0;i<3;++i)p.push_back(w.add_particle(ball({double(i),0,0},{},i==1?1:0,0.1)));
   w.add_distance(p[0],p[1],0.01);w.add_distance(p[1],p[2],0.01);
   if(bend)CHECK(w.add_bending(p[0],p[1],p[2],0.001));
   run(w,1200);sag[bend]=-pos(w,p[1]).y;
  }
  CHECK(sag[1]>0&&sag[1]<sag[0]*0.5);
 }
 { // rest, no creep, sleep, wake
  World w;w.add_plane({0,1,0},0);const auto id=w.add_particle(ball({0,0.25,0}));
  run(w,600);
  CHECK(close(pos(w,id).y,0.25,1e-6)&&w.sleeping(id)&&w.stats().sleeping==1);
  CHECK(w.apply_impulse(id,{0,3,0})&&!w.sleeping(id));run(w,10);CHECK(pos(w,id).y>0.4);
 }
 { // restitution: apex of rebound is e^2 of the drop height
  for(const double e:{0.0,0.5,0.8}){
   World w;w.add_plane({0,1,0},0,e);const auto id=w.add_particle(ball({0,2.25,0}));
   double apex=0;bool hit=false;
   for(int i=0;i<400;++i){w.step();const double y=pos(w,id).y-0.25;if(y<1e-6)hit=true;
    if(hit){apex=(std::max)(apex,y);if(apex>0.05&&vel(w,id).y<0)break;}}
   CHECK(hit&&close(apex,e*e*2.0,0.08));
  }
 }
 { // static friction holds below atan(mu); above it a = g(sin - mu_d cos)
  const double angles[2][2]={{0.3420201433256687,0.9396926207859084},{0.6427876096865393,0.766044443118978}}; // 20, 40 deg
  for(int k=0;k<2;++k){
   const double s=angles[k][0],co=angles[k][1];
   Config c;c.sleep_steps=0;World w(c);w.add_plane({s,co,0},0,0,0.5,0.4);
   auto d=ball({s*0.25,co*0.25,0});d.static_friction=0.5;d.dynamic_friction=0.4;
   const auto id=w.add_particle(d);const Vec3 start=pos(w,id);
   run(w,240);
   const double moved=length(pos(w,id)-start);
   if(k==0)CHECK(close(moved,0,1e-6));
   else{const double a=9.81*(s-0.4*co);CHECK(close(moved,0.5*a*4,0.03*0.5*a*4));}
  }
 }
 { // sliding stop distance v^2/(2 mu g), friction never reverses motion
  Config c;c.sleep_steps=0;World w(c);w.add_plane({0,1,0},0,0,0.5,0.4);
  auto d=ball({0,0.25,0},{4,0,0});d.static_friction=0.5;d.dynamic_friction=0.4;const auto id=w.add_particle(d);
  run(w,600);
  CHECK(close(pos(w,id).x,16/(2*0.4*9.81),0.05)&&close(vel(w,id).x,0,1e-6));
 }
 { // CCD: no tunnelling through a static sphere, each other, or a plane
  World w(space());
  const auto wall=w.add_particle(ball({0,0,0},{},0,0.05)),bullet=w.add_particle(ball({-3,0,0},{500,0,0},1,0.05));
  const auto a=w.add_particle(ball({-2,5,0},{400,0,0},1,0.05)),b=w.add_particle(ball({2,5,0},{-400,0,0},1,0.05));
  run(w,30);
  CHECK(wall&&pos(w,bullet).x<-0.09);CHECK(pos(w,a).x<pos(w,b).x);
  CHECK(close(vel(w,a).x+vel(w,b).x,0,1e-6));
  World f(space());f.add_plane({0,1,0},0);const auto p=f.add_particle(ball({0,5,0},{0,-900,0},1,0.05));
  run(f,10);CHECK(pos(f,p).y>=0.05-1e-9);
 }
 { // a near miss is not deflected
  World w(space());w.add_particle(ball({0,0,0},{},0,0.1));
  const auto id=w.add_particle(ball({-1,0.21,0},{100,0,0},1,0.1));
  run(w,6);CHECK(close(pos(w,id).y,0.21,1e-12)&&close(vel(w,id).x,100,1e-9));
 }
 { // momentum is conserved in an off-centre collision
  World w(space());const auto a=w.add_particle(ball({-1,0.1,0},{3,0,0},1)),b=w.add_particle(ball({1,-0.1,0},{-1,0,0},0.5));
  run(w,240);
  const Vec3 p=vel(w,a)+vel(w,b)*2.0;CHECK(close(p.x,1,1e-9)&&close(p.y,0,1e-9));
 }
 { // islands: a column settles and sleeps; disturbing one leaves the other
  World w;w.add_plane({0,1,0},0);std::vector<ParticleId> left,right;
  for(int i=0;i<5;++i){left.push_back(w.add_particle(ball({0,0.25+i*0.5,0})));right.push_back(w.add_particle(ball({10,0.25+i*0.5,0})));}
  run(w,600);
  CHECK(w.stats().sleeping==10);
  CHECK(close(pos(w,left[4]).y,2.25,0.02));
  w.apply_impulse(left[0],{1,0,0});w.step();
  CHECK(!w.sleeping(left[4])&&w.sleeping(right[0])&&w.sleeping(right[4]));
 }
 { // a mover wakes a sleeper it hits; removing a support wakes what rests on it
  World w;w.add_plane({0,1,0},0);const auto rest=w.add_particle(ball({0,0.25,0}));
  run(w,300);CHECK(w.sleeping(rest));
  w.add_particle(ball({-3,0.25,0},{8,0,0}));run(w,60);CHECK(pos(w,rest).x>0.1);
  World s;s.add_plane({0,1,0},0);const auto low=s.add_particle(ball({0,0.25,0})),high=s.add_particle(ball({0,0.75,0}));
  run(s,600);CHECK(s.sleeping(high));
  CHECK(s.remove_particle(low)&&!s.remove_particle(low));run(s,120);CHECK(close(pos(s,high).y,0.25,0.01));
  const auto reused=s.add_particle(ball({5,1,0}));CHECK(reused&&reused!=low&&!s.set_velocity(low,{}));
 }
 { // broadphase equals brute force, including very large boxes
  std::uint64_t seed=7;const auto random=[&seed]{seed=seed*6364136223846793005ull+1442695040888963407ull;return double(seed>>11)/9007199254740992.0;};
  for(int round=0;round<20;++round){
   std::vector<Aabb> boxes;
   for(int i=0;i<300;++i){Vec3 a{random()*20-10,random()*20-10,random()*20-10};const double s=i%97==0?15:random();boxes.push_back({a,a+Vec3{s,s,s}});}
   std::vector<std::pair<std::uint32_t,std::uint32_t>> brute;
   for(std::uint32_t i=0;i<300;++i)for(std::uint32_t j=i+1;j<300;++j)if(overlap(boxes[i],boxes[j]))brute.push_back({i,j});
   CHECK(broadphase(boxes,1.0)==brute);
  }
 }
 { // replay is bit exact from a snapshot; a changed input is detected
  std::vector<ParticleId> ids;World w=scene(ids);run(w,60);
  const World snapshot=w;ReplayLog log;
  for(int i=0;i<600;++i){
   if(i%50==0){const Input in{w.step_count(),Input::Kind::Impulse,ids[std::size_t(i/5)],{0.5,2,-0.5}};CHECK(apply(w,in));log.inputs.push_back(in);}
   w.step();log.hashes.push_back(w.state_hash());
  }
  CHECK(!verify_replay(snapshot,log));
  auto bad=log;bad.inputs[3].value.x+=1e-12;
  const auto where=verify_replay(snapshot,bad);CHECK(where&&*where==150);
  for(auto id:ids){const Vec3 x=pos(w,id);CHECK(finite(x)&&x.y>0.05&&length(x)<100);}
  std::printf("scene hash %016llx\n",static_cast<unsigned long long>(w.state_hash()));
 }
 { // stress: heavily violated chains and a dense pile stay bounded
  for(std::uint32_t iterations:{2u,8u,20u}){
   Config c;c.iterations=iterations;c.sleep_steps=0;World w(c);w.add_plane({0,1,0},0);
   std::vector<ParticleId> p;
   for(int i=0;i<60;++i)p.push_back(w.add_particle(ball({double(i%7)*3-9,1.0+i*0.3,double(i%5)-2},{},1,0.1)));
   for(int i=0;i+2<60;++i){w.add_distance(p[i],p[i+1],0,0.2);w.add_bending(p[i],p[i+1],p[i+2],0,0.0);}
   double fastest=0;
   for(int step=0;step<1200;++step){w.step();if(step>600)for(auto id:p)fastest=(std::max)(fastest,length(vel(w,id)));}
   for(auto id:p){const Vec3 x=pos(w,id);CHECK(finite(x)&&length(x)<200&&x.y>0.0);}
   std::printf("stress iterations=%u fastest late speed %.3f\n",iterations,fastest);
  }
 }
 { // fixed clock: exact step count for irregular frame times
  FixedClock clock;std::uint64_t total=0,steps=0;
  while(total<100000000000ull){const std::uint64_t dt=1000000+total%31000000;total+=dt;steps+=clock.advance(dt);}
  CHECK(steps==total*120/1000000000ull&&clock.dropped_steps()==0);
  CHECK(clock.advance(1000000000ull)==8&&clock.dropped_steps()>=111);
 }
 { // invalid input is refused
  World w;const double nan=std::nan("");
  CHECK(!w.add_particle(ball({nan,0,0}))&&!w.add_particle(ball({},{},-1))&&!w.add_particle(ball({},{},1,0)));
  const auto id=w.add_particle(ball({}));
  CHECK(!w.set_velocity(id,{nan,0,0})&&!w.set_position(id,{1e30,0,0})&&!w.add_distance(id,id)&&!w.add_plane({},0));
 }
 { // stage bridge: same motion as BasicPhysics
  mtb::stage::BasicPhysics basic;StageProvider mtbx;mtb::stage::PhysicsBridge a,b;
  CHECK(a.select(mtb::stage::PhysicsProvider::MTBX,basic.callbacks()));
  CHECK(b.select(mtb::stage::PhysicsProvider::MTBX,mtbx.callbacks()));
  CHECK(a.add_body({1,10,20,300,-40})&&b.add_body({1,10,20,300,-40}));
  for(int i=0;i<600;++i){CHECK(a.advance(1.0/60));CHECK(b.advance(1.0/60));}
  mtb::stage::PhysicsBodyState x,y;CHECK(a.read(1,x)&&b.read(1,y));
  CHECK(close(x.x,y.x,1e-8)&&close(x.y,y.y,1e-8)&&x.vx==y.vx&&x.vy==y.vy);
 }
 if(!failures)std::puts("mtbx_physics_v10_test: all passed");
 return failures?1:0;
}
