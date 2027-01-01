#pragma once
#include "angular.hpp"
namespace mtbx::core {
// Apply a world-space contact impulse at an offset from the centre of mass.
inline void contact_impulse(Body& b, AngularBody& a, Vec offset, Vec impulse){
 if(!finite(b.velocity)||!finite(a.velocity)||!finite(offset)||!finite(impulse)||!std::isfinite(b.inverseMass)||!std::isfinite(a.inverseInertia)||b.inverseMass<0||a.inverseInertia<0) throw std::invalid_argument("invalid impulse");
 if(b.inverseMass==0)return;
 Vec torque{offset.y*impulse.z-offset.z*impulse.y,offset.z*impulse.x-offset.x*impulse.z,offset.x*impulse.y-offset.y*impulse.x};
 Vec v{b.velocity.x+impulse.x*b.inverseMass,b.velocity.y+impulse.y*b.inverseMass,b.velocity.z+impulse.z*b.inverseMass};
 Vec w=a.velocity;
 if(a.inverseInertia>0)w={w.x+torque.x*a.inverseInertia,w.y+torque.y*a.inverseInertia,w.z+torque.z*a.inverseInertia};
 if(!finite(v)||!finite(w))throw std::overflow_error("impulse overflow");
 b.velocity=v;a.velocity=w;
}
}
