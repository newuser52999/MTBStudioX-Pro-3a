#pragma once
#include "mixed.hpp"
#include <optional>
namespace mtbx::core {
// Distance to a fixed AABB is convex along a linear trajectory.
inline std::optional<double> sphere_box_toi(const SphereBody& s,const BoxBody& b,double dt){
 sphere_box_contact(s,b);
 if(!std::isfinite(dt)||dt<0)throw std::invalid_argument("dt");
 auto sv=s.body.inverseMass>0?s.body.velocity:Vec{},bv=b.body.inverseMass>0?b.body.velocity:Vec{};
 double p[]={s.body.position.x-b.body.position.x,s.body.position.y-b.body.position.y,s.body.position.z-b.body.position.z};
 double v[]={sv.x-bv.x,sv.y-bv.y,sv.z-bv.z}; double h[]={b.half.x,b.half.y,b.half.z};
 for(int i=0;i<3;++i)if(!std::isfinite(p[i])||!std::isfinite(v[i])||!std::isfinite(p[i]+v[i]*dt))throw std::overflow_error("trajectory");
 auto distance=[&](double t){double q[3];for(int i=0;i<3;++i)q[i]=std::max(0.0,std::abs(p[i]+v[i]*t)-h[i]);return std::hypot(q[0],q[1],q[2]);};
 if(distance(0)<=s.radius)return 0.0;
 double lo=0,hi=dt;
 for(int k=0;k<100;++k){double a=lo+(hi-lo)/3,beta=hi-(hi-lo)/3;if(distance(a)<=distance(beta))hi=beta;else lo=a;}
 double end=lo+(hi-lo)/2;if(distance(dt)<distance(end))end=dt;
 if(distance(end)>s.radius)return {};
 lo=0;hi=end;for(int k=0;k<100;++k){double m=lo+(hi-lo)/2;if(distance(m)<=s.radius)hi=m;else lo=m;}return hi;
}
}
