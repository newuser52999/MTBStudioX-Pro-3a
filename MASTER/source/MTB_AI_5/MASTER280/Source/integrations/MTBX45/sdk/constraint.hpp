#pragma once
#include "mtbx.hpp"
namespace mtbx::core {
// Position-only distance constraint; velocity correction belongs to solver.
inline void constrain_distance(Body& a, Body& b, double target, double stiffness=1){
 if(&a==&b || !finite(a.position)||!finite(b.position)||!std::isfinite(target)||target<0||!std::isfinite(stiffness)||stiffness<0||stiffness>1||!std::isfinite(a.inverseMass)||!std::isfinite(b.inverseMass)||a.inverseMass<0||b.inverseMass<0) throw std::invalid_argument("invalid constraint");
 Vec d{b.position.x-a.position.x,b.position.y-a.position.y,b.position.z-a.position.z};
 double l=std::hypot(d.x,d.y,d.z), w=a.inverseMass+b.inverseMass;
 if(!std::isfinite(l)||!std::isfinite(w))throw std::overflow_error("constraint overflow");
 if(w==0||stiffness==0)return;
 Vec n=l>0?Vec{d.x/l,d.y/l,d.z/l}:Vec{1,0,0};
 double c=(l-target)*stiffness, ca=c*(a.inverseMass/w), cb=c*(b.inverseMass/w);
 Vec x{a.position.x+n.x*ca,a.position.y+n.y*ca,a.position.z+n.z*ca};
 Vec y{b.position.x-n.x*cb,b.position.y-n.y*cb,b.position.z-n.z*cb};
 if(!finite(x)||!finite(y))throw std::overflow_error("constraint overflow");
 a.position=x;b.position=y;
}
}
