#pragma once
#include <cmath>
#include <algorithm>
#include <stdexcept>
namespace mtbx::core {
struct Vec { double x{},y{},z{}; };
inline bool finite(Vec v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
struct Body { Vec position,velocity; double inverseMass{1}; };
inline void step(Body& b, Vec force, Vec gravity, double dt){
 if(!finite(b.position)||!finite(b.velocity)||!finite(force)||!finite(gravity)||!std::isfinite(dt)||dt<=0||dt>0.1||!std::isfinite(b.inverseMass)||b.inverseMass<0) throw std::invalid_argument("invalid physics input");
 if(b.inverseMass==0)return;
 Body n=b;
 n.velocity={b.velocity.x+(force.x*b.inverseMass+gravity.x)*dt,b.velocity.y+(force.y*b.inverseMass+gravity.y)*dt,b.velocity.z+(force.z*b.inverseMass+gravity.z)*dt};
 n.position={b.position.x+n.velocity.x*dt,b.position.y+n.velocity.y*dt,b.position.z+n.velocity.z*dt};
 if(!finite(n.position)||!finite(n.velocity))throw std::overflow_error("physics overflow");
 b=n;
}
// Optional frictionless plane contact; commits only after validation.
inline void step_ground(Body& b, Vec force, Vec gravity, double dt,
                        double floorY, double restitution){
 if(!std::isfinite(floorY)||!std::isfinite(restitution)||restitution<0||restitution>1)
   throw std::invalid_argument("invalid ground parameters");
 Body n=b;
 step(n,force,gravity,dt);
 if(n.inverseMass>0 && n.position.y<=floorY){
   n.position.y=floorY;
   if(n.velocity.y<0)n.velocity.y=-n.velocity.y*restitution;
 }
 b=n;
}
}
