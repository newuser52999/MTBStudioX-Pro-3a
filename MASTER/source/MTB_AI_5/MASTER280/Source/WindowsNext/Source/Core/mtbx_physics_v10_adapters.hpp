#pragma once
// Boundaries to the existing runtime. The "HM AML V10" sources are not in the
// repository, so vector conversion is by shape (.x .y .z) and is unverified
// against HM AML V10 types.
#include "mtbx_physics_v10.hpp"
#include "stage_physics_bridge.hpp"
#include <map>

namespace mtb::mtbx::v10 {

template<class V> Vec3 from_xyz(const V& v){return {double(v.x),double(v.y),double(v.z)};}
template<class V> V to_xyz(Vec3 v){
 V out{};
 out.x=static_cast<decltype(out.x)>(v.x);out.y=static_cast<decltype(out.y)>(v.y);out.z=static_cast<decltype(out.z)>(v.z);
 return out;
}
// For mtb::physics::hip_adapter::ParticleState or a type of the same shape.
template<class State> ParticleDesc from_particle_state(const State& s){
 ParticleDesc d;d.position=from_xyz(s.position);d.velocity=from_xyz(s.velocity);
 d.inverse_mass=double(s.inverse_mass);d.radius=double(s.radius);return d;
}

// Provider for stage::PhysicsBridge with BasicPhysics semantics: velocity
// integration only; the bridge and character controllers do collision and
// gravity. Each 120 Hz bridge step runs one tick. callbacks() refers
// to this object, which must outlive the bridge's use of it.
class StageProvider {
 static Config config(){
  Config c;c.gravity={};c.sleep_steps=0;c.max_speed=1.0e9;return c;
 }
 World world_{config()};
 std::map<std::uint64_t,ParticleId> bodies_;
 double accumulator_=0;
public:
 StageProvider()=default;
 StageProvider(const StageProvider&)=delete;
 StageProvider& operator=(const StageProvider&)=delete;
 std::size_t size()const{return bodies_.size();}
 stage::PhysicsCallbacks callbacks(){
  stage::PhysicsCallbacks c;
  c.ready=[]{return true;};
  c.add_body=[this](const stage::PhysicsBodyState& b){
   if(!b.object_id||bodies_.count(b.object_id))return false;
   ParticleDesc d;d.position={b.x,b.y,0};d.velocity={b.vx,b.vy,0};d.collides=false;
   const auto id=world_.add_particle(d);
   if(!id)return false;
   bodies_[b.object_id]=id;return true;
  };
  c.set_velocity=[this](std::uint64_t id,double x,double y){
   const auto i=bodies_.find(id);return i!=bodies_.end()&&world_.set_velocity(i->second,{x,y,0});
  };
  c.set_position=[this](std::uint64_t id,double x,double y){
   const auto i=bodies_.find(id);return i!=bodies_.end()&&world_.set_position(i->second,{x,y,0});
  };
  c.remove_body=[this](std::uint64_t id){
   const auto i=bodies_.find(id);
   if(i==bodies_.end()||!world_.remove_particle(i->second))return false;
   bodies_.erase(i);return true;
  };
  c.step=[this](double dt){
   if(!std::isfinite(dt)||dt<0||dt>.25)return false;
   accumulator_+=dt;
   while(accumulator_>=kStep*(1-1e-9)){world_.step();accumulator_-=kStep;}
   return true;
  };
  c.read_body=[this](std::uint64_t id,stage::PhysicsBodyState& out){
   const auto i=bodies_.find(id);Vec3 x,v;
   if(i==bodies_.end()||!world_.read(i->second,x,v))return false;
   out={id,x.x,x.y,v.x,v.y};return true;
  };
  c.clear=[this]{world_=World{config()};bodies_.clear();accumulator_=0;};
  return c;
 }
};

} // namespace mtb::mtbx::v10
