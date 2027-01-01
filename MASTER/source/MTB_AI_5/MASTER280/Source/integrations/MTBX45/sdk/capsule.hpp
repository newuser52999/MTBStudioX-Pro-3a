#pragma once
#include "mixed.hpp"
namespace mtbx::core {
struct Capsule { Vec a,b; double radius; };
inline BoxContact capsule_sphere_contact(const Capsule& c,const SphereBody& s){
 if(!finite(c.a)||!finite(c.b)||!std::isfinite(c.radius)||c.radius<=0||!finite(s.body.position)||!std::isfinite(s.radius)||s.radius<=0)throw std::invalid_argument("capsule");
 Vec d{c.b.x-c.a.x,c.b.y-c.a.y,c.b.z-c.a.z}; auto p=s.body.position; Vec v{p.x-c.a.x,p.y-c.a.y,p.z-c.a.z};
 double len=std::hypot(d.x,d.y,d.z); if(!std::isfinite(len)||!finite(v))throw std::overflow_error("segment");
 Vec n{}; double t=0; if(len>0){n={d.x/len,d.y/len,d.z/len};t=std::clamp(v.x*n.x+v.y*n.y+v.z*n.z,0.0,len);}
 Vec q{v.x-t*n.x,v.y-t*n.y,v.z-t*n.z}; double dist=std::hypot(q.x,q.y,q.z),r=c.radius+s.radius;
 if(!std::isfinite(dist)||!std::isfinite(r))throw std::overflow_error("contact");
 if(dist>=r)return {};
 if(dist>0)return {{q.x/dist,q.y/dist,q.z/dist},r-dist};
 Vec axis=std::abs(n.x)<0.9?Vec{1,0,0}:Vec{0,1,0}; double dot=axis.x*n.x+axis.y*n.y+axis.z*n.z; axis={axis.x-dot*n.x,axis.y-dot*n.y,axis.z-dot*n.z}; double l=std::hypot(axis.x,axis.y,axis.z);return {{axis.x/l,axis.y/l,axis.z/l},r};
}
}
