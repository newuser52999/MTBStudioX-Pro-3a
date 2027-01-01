#pragma once
#include "mtbx.hpp"
namespace mtbx::core {
// Point-plane Coulomb friction; no angular response or persistent contact cache.
inline void step_ground_friction(Body& b, Vec force, Vec gravity, double dt,
 double floorY, double restitution, double mu){
 if(!std::isfinite(mu)||mu<0) throw std::invalid_argument("invalid friction");
 Body free=b, resolved=b;
 step(free,force,gravity,dt);
 step_ground(resolved,force,gravity,dt,floorY,restitution);
 if(b.inverseMass>0 && free.position.y<=floorY && free.velocity.y<0){
  double speed=std::hypot(free.velocity.x,free.velocity.z);
  double normal=resolved.velocity.y-free.velocity.y;
  double budget=mu==0?0:mu*normal;
  if(!std::isfinite(speed)||!std::isfinite(normal)||!std::isfinite(budget)) throw std::overflow_error("friction overflow");
  if(speed>0){double scale=1-std::min(1.0,budget/speed); resolved.velocity.x*=scale; resolved.velocity.z*=scale;}
 }
 b=resolved;
}
}
