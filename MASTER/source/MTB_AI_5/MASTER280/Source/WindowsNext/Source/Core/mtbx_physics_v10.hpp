#pragma once
// MTBX Physics V10: fixed 120 Hz XPBD particle runtime. C++17, header only, CPU.
// Determinism requires -ffp-contract=off (MSVC /fp:precise, no /fp:fast) on
// every translation unit that includes this file. Only + - * / sqrt and floor
// are used on simulation state.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

namespace mtb::mtbx::v10 {

inline constexpr std::uint32_t kStepHz=120;
inline constexpr double kStep=1.0/120.0;
inline constexpr double kMaxCoordinate=1.0e7;

struct Vec3 { double x=0,y=0,z=0; };
inline Vec3 operator+(Vec3 a,Vec3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline Vec3 operator-(Vec3 a,Vec3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline Vec3 operator*(Vec3 a,double s){return {a.x*s,a.y*s,a.z*s};}
inline double dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline double length(Vec3 a){return std::sqrt(dot(a,a));}
inline bool finite(Vec3 a){return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z);}
inline bool bounded(Vec3 a){return finite(a)&&std::abs(a.x)<=kMaxCoordinate&&std::abs(a.y)<=kMaxCoordinate&&std::abs(a.z)<=kMaxCoordinate;}

struct Config {
 Vec3 gravity{0,-9.81,0};
 std::uint32_t iterations=8;
 double warm_start=0.8;           // fraction of last step's lambda reapplied
 double contact_margin=0.02;      // speculative contact distance
 double restitution_threshold=0.25; // slower impacts do not bounce
 double sleep_speed=0.01;
 std::uint32_t sleep_steps=60;    // 0 disables sleeping
 double max_speed=1000.0;
 std::size_t max_particles=65536;
};
struct ParticleDesc {
 Vec3 position{},velocity{};
 double inverse_mass=1.0;         // 0 = static
 double radius=0.25;
 double restitution=0.0;
 double static_friction=0.5,dynamic_friction=0.4;
 bool collides=true;
};
using ParticleId=std::uint64_t;   // generation<<32 | slot; 0 is never valid

struct Aabb { Vec3 lo,hi; };
inline bool overlap(const Aabb& a,const Aabb& b){
 return a.lo.x<=b.hi.x&&b.lo.x<=a.hi.x&&a.lo.y<=b.hi.y&&b.lo.y<=a.hi.y&&a.lo.z<=b.hi.z&&b.lo.z<=a.hi.z;
}
// Uniform-grid broadphase. Returns sorted unique (i<j) overlapping box pairs.
// Boxes spanning more than 64 cells are tested against every box instead.
inline std::vector<std::pair<std::uint32_t,std::uint32_t>> broadphase(const std::vector<Aabb>& boxes,double cell){
 std::vector<std::pair<std::uint32_t,std::uint32_t>> out;
 std::vector<std::pair<std::uint64_t,std::uint32_t>> grid;
 std::vector<std::uint32_t> large;
 if(!(cell>0))cell=1;
 const auto index=[cell](double v){return static_cast<std::int64_t>(std::floor((std::max)(-1.0e15,(std::min)(1.0e15,v/cell))));};
 for(std::uint32_t i=0;i<boxes.size();++i){
  const Aabb& b=boxes[i];
  const std::int64_t x0=index(b.lo.x),x1=index(b.hi.x),y0=index(b.lo.y),y1=index(b.hi.y),z0=index(b.lo.z),z1=index(b.hi.z);
  const double cells=double(x1-x0+1)*double(y1-y0+1)*double(z1-z0+1);
  if(cells>64){large.push_back(i);continue;}
  for(auto x=x0;x<=x1;++x)for(auto y=y0;y<=y1;++y)for(auto z=z0;z<=z1;++z){
   const std::uint64_t m=(1u<<21)-1; // wrapped keys only add candidates
   grid.push_back({((std::uint64_t(x)&m)<<42)|((std::uint64_t(y)&m)<<21)|(std::uint64_t(z)&m),i});
  }
 }
 std::sort(grid.begin(),grid.end());
 const auto consider=[&](std::uint32_t a,std::uint32_t b){
  if(a!=b&&overlap(boxes[a],boxes[b]))out.push_back({(std::min)(a,b),(std::max)(a,b)});
 };
 for(std::size_t first=0;first<grid.size();){
  std::size_t last=first+1;while(last<grid.size()&&grid[last].first==grid[first].first)++last;
  for(std::size_t i=first;i<last;++i)for(std::size_t j=i+1;j<last;++j)consider(grid[i].second,grid[j].second);
  first=last;
 }
 for(auto a:large)for(std::uint32_t b=0;b<boxes.size();++b)consider(a,b);
 std::sort(out.begin(),out.end());
 out.erase(std::unique(out.begin(),out.end()),out.end());
 return out;
}

// Integer 120 Hz accumulator: no rounding drift for any frame pattern.
class FixedClock {
 std::uint64_t accumulator_=0,dropped_=0; // units of 1/120 ns
public:
 std::uint32_t advance(std::uint64_t nanoseconds,std::uint32_t max_steps=8){
  constexpr std::uint64_t second=1000000000ull;
  nanoseconds=(std::min)(nanoseconds,second*60);
  accumulator_+=nanoseconds*kStepHz;
  const std::uint64_t due=accumulator_/second;
  accumulator_%=second;
  if(due>max_steps){dropped_+=due-max_steps;return max_steps;}
  return static_cast<std::uint32_t>(due);
 }
 std::uint64_t dropped_steps()const{return dropped_;}
 double alpha()const{return double(accumulator_)/1.0e9;} // for render interpolation
};

struct StepStats { std::size_t candidate_pairs=0,contacts=0,islands=0,sleeping=0; };

// A World is a value: copying it takes a complete snapshot, warm-start cache
// included. Not thread-safe; one thread owns it at a time.
class World {
 struct Particle {
  ParticleDesc d;                 // d.position / d.velocity are the live state
  Vec3 previous{};
  std::uint32_t generation=0,quiet=0;
  std::uint64_t sleep_group=0;    // non-zero while asleep
  bool alive=false,corrected=false;
 };
 struct Distance { std::uint32_t a,b; double rest,compliance,lambda; };
 struct Bending { std::uint32_t a,v,c; double rest,compliance,lambda; };
 struct Plane { Vec3 normal; double offset,restitution,static_friction,dynamic_friction; };
 struct Contact {
  std::uint64_t key; std::uint32_t a,b; bool plane,stuck,bounced;
  Vec3 n; double separation,lambda,approach,e,mu_s,mu_d;
 };
 Config config_;
 std::vector<Particle> particles_;
 std::vector<std::uint32_t> free_;
 std::vector<Distance> distances_;
 std::vector<Bending> bendings_;
 std::vector<Plane> planes_;
 std::vector<std::pair<std::uint64_t,double>> cache_; // sorted contact lambdas
 std::uint64_t steps_=0,next_group_=1;
 StepStats stats_;

 Particle* get(ParticleId id){
  const auto slot=static_cast<std::uint32_t>(id);
  if(slot>=particles_.size())return nullptr;
  Particle& p=particles_[slot];
  return p.alive&&p.generation==static_cast<std::uint32_t>(id>>32)?&p:nullptr;
 }
 static bool dynamic(const Particle& p){return p.alive&&p.d.inverse_mass>0;}
 static bool awake(const Particle& p){return dynamic(p)&&!p.sleep_group;}
 double weight(std::uint32_t s)const{return particles_[s].sleep_group?0.0:particles_[s].d.inverse_mass;}
 void wake_slot(std::uint32_t slot){
  const auto group=particles_[slot].sleep_group;
  particles_[slot].quiet=0;
  if(!group)return;
  for(auto& p:particles_)if(p.sleep_group==group){p.sleep_group=0;p.quiet=0;}
 }
 void move(std::uint32_t s,Vec3 delta){
  particles_[s].d.position=particles_[s].d.position+delta;
  particles_[s].corrected=true;
 }
 static std::uint32_t root(std::vector<std::uint32_t>& parent,std::uint32_t i){
  while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}
  return i;
 }
 void apply_distance(const Distance& c,double impulse){
  const Vec3 d=particles_[c.a].d.position-particles_[c.b].d.position;
  const double len=length(d);
  if(len<1e-12)return;
  const Vec3 n=d*(1.0/len);
  move(c.a,n*(impulse*weight(c.a)));move(c.b,n*(-impulse*weight(c.b)));
 }
 void solve_distance(Distance& c){
  const double wa=weight(c.a),wb=weight(c.b),alpha=c.compliance/(kStep*kStep),denom=wa+wb+alpha;
  if(!(wa+wb>0))return;
  const double C=length(particles_[c.a].d.position-particles_[c.b].d.position)-c.rest;
  const double dl=(-C-alpha*c.lambda)/denom;
  c.lambda+=dl;apply_distance(c,dl);
 }
 // C = |x_v - centroid(a,v,c)| - rest. Gradients 2/3 n at v, -1/3 n at a, c,
 // so linear momentum is conserved.
 bool bend_frame(const Bending& c,Vec3& n,double& C)const{
  const Vec3 centre=(particles_[c.a].d.position+particles_[c.v].d.position+particles_[c.c].d.position)*(1.0/3.0);
  const Vec3 d=particles_[c.v].d.position-centre;
  const double len=length(d);
  C=len-c.rest;
  if(len<1e-12)return false;
  n=d*(1.0/len);return true;
 }
 void apply_bending(const Bending& c,Vec3 n,double impulse){
  move(c.v,n*(impulse*weight(c.v)*(2.0/3.0)));
  move(c.a,n*(-impulse*weight(c.a)/3.0));move(c.c,n*(-impulse*weight(c.c)/3.0));
 }
 void solve_bending(Bending& c){
  Vec3 n;double C;
  if(!bend_frame(c,n,C))return;
  const double w=weight(c.v)*4.0/9.0+(weight(c.a)+weight(c.c))/9.0,alpha=c.compliance/(kStep*kStep);
  if(!(w>0))return;
  const double dl=(-C-alpha*c.lambda)/(w+alpha);
  c.lambda+=dl;apply_bending(c,n,dl);
 }
 double gap(const Contact& c)const{
  const Vec3 pa=particles_[c.a].d.position;
  return (c.plane?dot(c.n,pa):dot(c.n,pa-particles_[c.b].d.position))-c.separation;
 }
 void apply_contact(const Contact& c,Vec3 direction,double impulse){
  move(c.a,direction*(impulse*weight(c.a)));
  if(!c.plane)move(c.b,direction*(-impulse*weight(c.b)));
 }
 double contact_weight(const Contact& c)const{return weight(c.a)+(c.plane?0.0:weight(c.b));}

 std::vector<Contact> find_contacts(){
  std::vector<Contact> contacts;
  std::vector<std::uint32_t> slots;
  std::vector<Aabb> boxes;
  double largest=0;
  for(std::uint32_t s=0;s<particles_.size();++s){
   const Particle& p=particles_[s];
   if(!p.alive||!p.d.collides)continue;
   const double pad=p.d.radius+config_.contact_margin*0.5;
   const Vec3 a=p.previous,b=p.d.position;
   boxes.push_back({{(std::min)(a.x,b.x)-pad,(std::min)(a.y,b.y)-pad,(std::min)(a.z,b.z)-pad},
                    {(std::max)(a.x,b.x)+pad,(std::max)(a.y,b.y)+pad,(std::max)(a.z,b.z)+pad}});
   slots.push_back(s);largest=(std::max)(largest,p.d.radius);
  }
  std::vector<std::uint64_t> joined;
  for(const auto& c:distances_)joined.push_back((std::uint64_t((std::min)(c.a,c.b))<<32)|(std::max)(c.a,c.b));
  std::sort(joined.begin(),joined.end());
  const auto pairs=broadphase(boxes,2*largest+config_.contact_margin);
  stats_.candidate_pairs=pairs.size();
  for(const auto& pair:pairs){
   const std::uint32_t a=slots[pair.first],b=slots[pair.second];
   const Particle& A=particles_[a],&B=particles_[b];
   if(!awake(A)&&!awake(B))continue;
   const std::uint64_t key=(std::uint64_t(a)<<32)|b;
   if(std::binary_search(joined.begin(),joined.end(),key))continue;
   // Swept spheres: relative position rel(t)=d0+u*t over the step.
   const Vec3 d0=A.previous-B.previous,u=(A.d.position-B.d.position)-d0;
   const double reach=A.d.radius+B.d.radius,uu=dot(u,u),du=dot(d0,u),dd=dot(d0,d0);
   const double closest=uu>0?(std::max)(0.0,(std::min)(1.0,-du/uu)):0.0;
   const Vec3 nearest=d0+u*closest;
   const double dmin=length(nearest);
   if(dmin>=reach+config_.contact_margin)continue;
   Vec3 at=nearest;
   if(dd<=reach*reach)at=d0;
   else if(dmin<reach&&uu>0){ // first time of impact
    const double disc=du*du-uu*(dd-reach*reach);
    const double toi=(-du-std::sqrt((std::max)(0.0,disc)))/uu;
    at=d0+u*(std::max)(0.0,(std::min)(1.0,toi));
   }
   const double len=length(at);
   const Vec3 n=len>1e-12?at*(1.0/len):Vec3{1,0,0};
   contacts.push_back({key,a,b,false,false,false,n,reach,0,0,
    (std::max)(A.d.restitution,B.d.restitution),
    std::sqrt(A.d.static_friction*B.d.static_friction),std::sqrt(A.d.dynamic_friction*B.d.dynamic_friction)});
  }
  for(const auto s:slots){
   const Particle& p=particles_[s];
   if(!awake(p))continue;
   for(std::size_t k=0;k<planes_.size();++k){
    const Plane& plane=planes_[k];
    const double reach=plane.offset+p.d.radius;
    if((std::min)(dot(plane.normal,p.previous),dot(plane.normal,p.d.position))-reach>=config_.contact_margin)continue;
    contacts.push_back({(std::uint64_t(s)<<32)|(0x80000000u|static_cast<std::uint32_t>(k)),s,0,true,false,false,
     plane.normal,reach,0,0,(std::max)(p.d.restitution,plane.restitution),
     std::sqrt(p.d.static_friction*plane.static_friction),std::sqrt(p.d.dynamic_friction*plane.dynamic_friction)});
   }
  }
  std::sort(contacts.begin(),contacts.end(),[](const Contact& x,const Contact& y){return x.key<y.key;});
  return contacts;
 }
 // Islands: connected dynamic particles. Any awake member wakes the island.
 std::vector<std::uint32_t> build_islands(const std::vector<Contact>& contacts){
  std::vector<std::uint32_t> parent(particles_.size());
  for(std::uint32_t i=0;i<parent.size();++i)parent[i]=i;
  const auto join=[&](std::uint32_t a,std::uint32_t b){
   if(!dynamic(particles_[a])||!dynamic(particles_[b]))return;
   const auto x=root(parent,a),y=root(parent,b);
   if(x!=y)parent[(std::max)(x,y)]=(std::min)(x,y);
  };
  for(const auto& c:distances_)join(c.a,c.b);
  for(const auto& c:bendings_){join(c.a,c.v);join(c.v,c.c);}
  for(const auto& c:contacts)if(!c.plane)join(c.a,c.b);
  std::vector<std::pair<std::uint64_t,std::uint32_t>> asleep;
  for(std::uint32_t s=0;s<particles_.size();++s)if(dynamic(particles_[s])&&particles_[s].sleep_group)asleep.push_back({particles_[s].sleep_group,s});
  std::sort(asleep.begin(),asleep.end());
  for(std::size_t i=1;i<asleep.size();++i)if(asleep[i].first==asleep[i-1].first)join(asleep[i].second,asleep[i-1].second);
  std::vector<char> active(particles_.size(),0);
  for(std::uint32_t s=0;s<particles_.size();++s)if(awake(particles_[s]))active[root(parent,s)]=1;
  for(std::uint32_t s=0;s<particles_.size();++s){
   Particle& p=particles_[s];
   if(dynamic(p)&&p.sleep_group&&active[root(parent,s)])p.sleep_group=0; // quiet count kept
  }
  return parent;
 }
public:
 explicit World(const Config& config={}):config_(config){}
 const Config& config()const{return config_;}
 std::uint64_t step_count()const{return steps_;}
 const StepStats& stats()const{return stats_;}

 ParticleId add_particle(const ParticleDesc& d){
  if(!bounded(d.position)||!finite(d.velocity)||!(d.inverse_mass>=0&&d.inverse_mass<=1e6)||!(d.radius>0&&d.radius<=1e4)||
     !(d.restitution>=0&&d.restitution<=1)||!(d.static_friction>=0&&d.static_friction<=10)||
     !(d.dynamic_friction>=0&&d.dynamic_friction<=10))return 0;
  std::uint32_t slot;
  if(!free_.empty()){slot=free_.back();free_.pop_back();}
  else{
   if(particles_.size()>=config_.max_particles)return 0;
   slot=static_cast<std::uint32_t>(particles_.size());particles_.emplace_back();
  }
  Particle& p=particles_[slot];
  const auto generation=p.generation+1;
  p=Particle{};p.generation=generation;p.alive=true;p.d=d;p.previous=d.position;
  return (std::uint64_t(generation)<<32)|slot;
 }
 bool remove_particle(ParticleId id){
  if(!get(id))return false;
  const auto s=static_cast<std::uint32_t>(id);
  wake_all();
  distances_.erase(std::remove_if(distances_.begin(),distances_.end(),[s](const Distance& c){return c.a==s||c.b==s;}),distances_.end());
  bendings_.erase(std::remove_if(bendings_.begin(),bendings_.end(),[s](const Bending& c){return c.a==s||c.v==s||c.c==s;}),bendings_.end());
  cache_.erase(std::remove_if(cache_.begin(),cache_.end(),[s](const auto& e){
   return std::uint32_t(e.first>>32)==s||std::uint32_t(e.first)==s;}),cache_.end());
  particles_[s].alive=false;free_.push_back(s);
  return true;
 }
 bool add_distance(ParticleId a,ParticleId b,double compliance=0,std::optional<double> rest=std::nullopt){
  auto* A=get(a);auto* B=get(b);
  if(!A||!B||A==B||!(compliance>=0&&std::isfinite(compliance)))return false;
  const double value=rest?*rest:length(A->d.position-B->d.position);
  if(!(value>=0&&std::isfinite(value)))return false;
  distances_.push_back({std::uint32_t(a),std::uint32_t(b),value,compliance,0});
  wake_slot(std::uint32_t(a));wake_slot(std::uint32_t(b));return true;
 }
 bool add_bending(ParticleId a,ParticleId middle,ParticleId c,double compliance=0,std::optional<double> rest=std::nullopt){
  auto* A=get(a);auto* V=get(middle);auto* C=get(c);
  if(!A||!V||!C||A==V||A==C||V==C||!(compliance>=0&&std::isfinite(compliance)))return false;
  const Vec3 centre=(A->d.position+V->d.position+C->d.position)*(1.0/3.0);
  const double value=rest?*rest:length(V->d.position-centre);
  if(!(value>=0&&std::isfinite(value)))return false;
  bendings_.push_back({std::uint32_t(a),std::uint32_t(middle),std::uint32_t(c),value,compliance,0});
  wake_slot(std::uint32_t(a));wake_slot(std::uint32_t(middle));wake_slot(std::uint32_t(c));return true;
 }
 // Half-space n.x >= offset. The normal is normalised here.
 bool add_plane(Vec3 normal,double offset,double restitution=0,double static_friction=0.5,double dynamic_friction=0.4){
  const double len=length(normal);
  if(!(len>0&&std::isfinite(len)&&std::isfinite(offset)&&restitution>=0&&restitution<=1&&static_friction>=0&&dynamic_friction>=0))return false;
  planes_.push_back({normal*(1.0/len),offset/len,restitution,static_friction,dynamic_friction});
  wake_all();return true;
 }
 bool read(ParticleId id,Vec3& position,Vec3& velocity)const{
  auto* p=const_cast<World*>(this)->get(id);
  if(!p)return false;
  position=p->d.position;velocity=p->d.velocity;return true;
 }
 bool sleeping(ParticleId id)const{auto* p=const_cast<World*>(this)->get(id);return p&&p->sleep_group;}
 bool set_velocity(ParticleId id,Vec3 v){
  auto* p=get(id);
  if(!p||!finite(v))return false;
  wake_slot(std::uint32_t(id));p->d.velocity=v;return true;
 }
 bool set_position(ParticleId id,Vec3 x){
  auto* p=get(id);
  if(!p||!bounded(x))return false;
  if(p->d.inverse_mass>0)wake_slot(std::uint32_t(id));else wake_all();
  p->d.position=p->previous=x;return true;
 }
 bool apply_impulse(ParticleId id,Vec3 impulse){
  auto* p=get(id);
  if(!p||!finite(impulse)||!(p->d.inverse_mass>0))return false;
  const Vec3 next=p->d.velocity+impulse*p->d.inverse_mass;
  if(!finite(next))return false; // reject without waking or mutating the body
  wake_slot(std::uint32_t(id));p->d.velocity=next;return true;
 }
 void wake_all(){for(auto& p:particles_){p.sleep_group=0;p.quiet=0;}}

 // Exactly one 1/120 s step. Fixed order: slots, constraints as added,
 // contacts by key.
 void step(){
  const double h=kStep;
  const auto clamp_speed=[this](Vec3& v){
   const double s=length(v);
   if(std::isinf(s)&&finite(v)){
    // Squaring a finite large velocity can overflow. Scale before measuring.
    const double m=(std::max)({std::abs(v.x),std::abs(v.y),std::abs(v.z)});
    const Vec3 unit{v.x/m,v.y/m,v.z/m};
    const double scaled=length(unit);
    if(m>config_.max_speed/scaled)v=unit*(config_.max_speed/scaled);
   }else if(s>config_.max_speed)v=v*(config_.max_speed/s);
  };
  for(auto& p:particles_){
   if(!p.alive)continue;
   p.previous=p.d.position;p.corrected=false;
   if(!awake(p)){if(p.sleep_group)p.d.velocity={};continue;}
   p.d.velocity=p.d.velocity+config_.gravity*h;
   clamp_speed(p.d.velocity);
   p.d.position=p.d.position+p.d.velocity*h;
  }
  auto contacts=find_contacts();
  auto parent=build_islands(contacts);
  for(auto& c:contacts){
   const Vec3 vb=c.plane?Vec3{}:particles_[c.b].d.velocity;
   c.approach=dot(c.n,particles_[c.a].d.velocity-vb);
  }
  // Warm start. Never reapply more than would close the violation present now:
  // replaying an old transient lambda in full makes Gauss-Seidel chains blow up.
  const auto bounded_start=[this](double lambda,double C,double w){
   const double full=-C/w,value=lambda*config_.warm_start;
   return full>=0?(std::max)(0.0,(std::min)(value,full)):(std::min)(0.0,(std::max)(value,full));
  };
  for(auto& c:distances_){
   const double w=weight(c.a)+weight(c.b);
   if(!(w>0))continue;
   c.lambda=bounded_start(c.lambda,length(particles_[c.a].d.position-particles_[c.b].d.position)-c.rest,w);
   apply_distance(c,c.lambda);
  }
  for(auto& c:bendings_){
   Vec3 n;double C;
   const double w=weight(c.v)*4.0/9.0+(weight(c.a)+weight(c.c))/9.0;
   if(!(w>0))continue;
   if(!bend_frame(c,n,C)){c.lambda=0;continue;}
   c.lambda=bounded_start(c.lambda,C,w);apply_bending(c,n,c.lambda);
  }
  for(auto& c:contacts){
   const auto found=std::lower_bound(cache_.begin(),cache_.end(),std::make_pair(c.key,0.0),
    [](const auto& x,const auto& y){return x.first<y.first;});
   const double w=contact_weight(c),C=gap(c);
   if(found==cache_.end()||found->first!=c.key||!(C<0)||!(w>0))continue;
   c.lambda=bounded_start(found->second,C,w);apply_contact(c,c.n,c.lambda);
  }
  for(std::uint32_t it=0;it<config_.iterations;++it){
   for(auto& c:distances_)solve_distance(c);
   for(auto& c:bendings_)solve_bending(c);
   for(auto& c:contacts){
    const double w=contact_weight(c);
    if(!(w>0))continue;
    const double next=(std::max)(0.0,c.lambda-gap(c)/w);
    apply_contact(c,c.n,next-c.lambda);c.lambda=next;
   }
  }
  // Static friction, on positions: cancel tangential slip inside the cone.
  for(auto& c:contacts){
   const double w=contact_weight(c);
   if(!(c.lambda>0&&w>0)||(c.approach< -config_.restitution_threshold&&c.e>0))continue;
   const Vec3 da=particles_[c.a].d.position-particles_[c.a].previous;
   const Vec3 db=c.plane?Vec3{}:particles_[c.b].d.position-particles_[c.b].previous;
   const Vec3 rel=da-db,slip=rel-c.n*dot(c.n,rel);
   const double len=length(slip);
   if(len<=c.mu_s*c.lambda*w){c.stuck=true;if(len>0)apply_contact(c,slip,-1.0/w);}
  }
  for(auto& p:particles_)if(awake(p)&&p.corrected){
   p.d.velocity=(p.d.position-p.previous)*(1.0/h);clamp_speed(p.d.velocity);
  }
  // Restitution and dynamic friction, on velocities.
  for(auto& c:contacts){
   const double w=contact_weight(c);
   if(!(c.lambda>0&&w>0))continue;
   const double wa=weight(c.a)/w,wb=c.plane?0.0:weight(c.b)/w;
   const auto push=[&](Vec3 dv){
    particles_[c.a].d.velocity=particles_[c.a].d.velocity+dv*wa;
    if(!c.plane)particles_[c.b].d.velocity=particles_[c.b].d.velocity-dv*wb;
   };
   const auto relative=[&]{return particles_[c.a].d.velocity-(c.plane?Vec3{}:particles_[c.b].d.velocity);};
   const double vn=dot(c.n,relative());
   double target=vn;
   if(c.approach< -config_.restitution_threshold&&c.e>0){target=-c.e*c.approach;c.bounced=true;}
   else if(c.approach<=0)target=0;
   push(c.n*(target-vn));
   if(!c.stuck){
    const Vec3 v=relative(),vt=v-c.n*dot(c.n,v);
    const double speed=length(vt);
    if(speed>0)push(vt*(-(std::min)(speed,c.mu_d*c.lambda*w/h)/speed));
   }
  }
  cache_.clear();
  for(const auto& c:contacts)if(c.lambda>0&&!c.bounced)cache_.push_back({c.key,c.lambda});
  // Sleeping, per island.
  std::vector<char> restless(particles_.size(),0),present(particles_.size(),0);
  for(std::uint32_t s=0;s<particles_.size();++s){
   Particle& p=particles_[s];
   if(!awake(p))continue;
   const auto r=root(parent,s);
   present[r]=1;
   if(length(p.d.velocity)<config_.sleep_speed){if(p.quiet<config_.sleep_steps)++p.quiet;}else p.quiet=0;
   if(!config_.sleep_steps||p.quiet<config_.sleep_steps)restless[r]=1;
  }
  std::vector<std::uint64_t> group(particles_.size(),0);
  stats_.islands=0;stats_.sleeping=0;stats_.contacts=contacts.size();
  for(std::uint32_t s=0;s<particles_.size();++s){
   Particle& p=particles_[s];
   if(awake(p)){
    const auto r=root(parent,s);
    if(!restless[r]){
     if(!group[r])group[r]=next_group_++;
     p.sleep_group=group[r];p.d.velocity={};
    }
   }
   if(p.alive&&p.sleep_group)++stats_.sleeping;
  }
  for(auto v:present)stats_.islands+=v;
  ++steps_;
 }

 // FNV-1a over the exact bits of all state that affects later steps.
 std::uint64_t state_hash()const{
  std::uint64_t hash=1469598103934665603ull;
  const auto mix=[&hash](std::uint64_t v){for(int i=0;i<8;++i){hash^=(v>>(i*8))&0xff;hash*=1099511628211ull;}};
  const auto real=[&mix](double v){std::uint64_t bits;std::memcpy(&bits,&v,sizeof bits);mix(bits);};
  const auto vec=[&real](Vec3 v){real(v.x);real(v.y);real(v.z);};
  for(const auto& p:particles_){
   mix(p.alive?p.generation:0);
   if(p.alive){vec(p.d.position);vec(p.d.velocity);mix(p.quiet);mix(p.sleep_group);}
  }
  for(const auto& c:distances_)real(c.lambda);
  for(const auto& c:bendings_)real(c.lambda);
  for(const auto& e:cache_){mix(e.first);real(e.second);}
  return hash;
 }
};

// Replay: record the inputs and the hash after each step, then run them again
// from a snapshot. Adding or removing bodies needs a new snapshot.
struct Input { enum class Kind{Velocity,Position,Impulse}; std::uint64_t step; Kind kind; ParticleId id; Vec3 value; };
struct ReplayLog { std::vector<Input> inputs; std::vector<std::uint64_t> hashes; };
inline bool apply(World& world,const Input& i){
 if(i.kind==Input::Kind::Velocity)return world.set_velocity(i.id,i.value);
 if(i.kind==Input::Kind::Position)return world.set_position(i.id,i.value);
 return world.apply_impulse(i.id,i.value);
}
// Index of the first step that differs, or nothing when the replay matches.
// Inputs must be in step order, with step = world.step_count() when applied.
inline std::optional<std::size_t> verify_replay(World world,const ReplayLog& log){
 std::size_t next=0;
 for(std::size_t i=0;i<log.hashes.size();++i){
  while(next<log.inputs.size()&&log.inputs[next].step==world.step_count())
   if(!apply(world,log.inputs[next++]))return i;
  world.step();
  if(world.state_hash()!=log.hashes[i])return i;
 }
 return std::nullopt;
}

} // namespace mtb::mtbx::v10
