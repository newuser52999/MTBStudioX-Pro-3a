#pragma once
#include "ccd.hpp"
#include "collision.hpp"
namespace mtbx::core {
// One frictionless linear sweep, then advance the remaining time.
inline bool step_swept_pair(Body& a,double ra,Body& b,double rb,double dt,double e){
 if(&a==&b || !std::isfinite(e)||e<0||e>1||!std::isfinite(a.inverseMass)||!std::isfinite(b.inverseMass)||a.inverseMass<0||b.inverseMass<0||!finite(a.velocity)||!finite(b.velocity))throw std::invalid_argument("invalid pair");
 Body x=a,y=b; auto vel=[](const Body& q){return q.inverseMass==0?Vec{}:q.velocity;};
 auto advance=[&](Body& q,double t){auto v=vel(q);q.position={q.position.x+v.x*t,q.position.y+v.y*t,q.position.z+v.z*t};if(!finite(q.position))throw std::overflow_error("advance overflow");};
 auto t=sphere_toi(x.position,vel(x),ra,y.position,vel(y),rb,dt);
 if(t){advance(x,*t);advance(y,*t);Vec d{y.position.x-x.position.x,y.position.y-x.position.y,y.position.z-x.position.z};double l=std::hypot(d.x,d.y,d.z),w=x.inverseMass+y.inverseMass,r=ra+rb;
 if(!std::isfinite(w)||!std::isfinite(l)||!std::isfinite(r))throw std::overflow_error("contact overflow");
 if(w>0){Vec n=l>0?Vec{d.x/l,d.y/l,d.z/l}:Vec{1,0,0};auto u=vel(x),v=vel(y);double s=(v.x-u.x)*n.x+(v.y-u.y)*n.y+(v.z-u.z)*n.z;auto add=[](Vec& p,Vec k,double f){p.x+=k.x*f;p.y+=k.y*f;p.z+=k.z*f;};double wa=x.inverseMass/w,wb=y.inverseMass/w,depth=std::max(0.,r-l);add(x.position,n,-depth*wa);add(y.position,n,depth*wb);if(!std::isfinite(s))throw std::overflow_error("relative velocity overflow");if(s<0){if(wa>0)add(x.velocity,n,s*wa*(1+e));if(wb>0)add(y.velocity,n,-s*wb*(1+e));}}
 }
 double remain=dt-t.value_or(0.);advance(x,remain);advance(y,remain);if(!finite(x.velocity)||!finite(y.velocity))throw std::overflow_error("response overflow");a=x;b=y;return t.has_value();
}
}
