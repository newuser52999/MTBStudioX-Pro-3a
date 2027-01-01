#pragma once
#include "mixed.hpp"
#include <optional>
namespace mtbx::core {
struct BoxSweep { double time; Vec normal; };
inline std::optional<BoxSweep> sweep_boxes(const BoxBody& a,const BoxBody& b,double dt){
 validate_box(a);validate_box(b);if(!std::isfinite(dt)||dt<0)throw std::invalid_argument("dt");
 double p[]={b.body.position.x-a.body.position.x,b.body.position.y-a.body.position.y,b.body.position.z-a.body.position.z};
 double v[]={ (b.body.inverseMass?b.body.velocity.x:0)-(a.body.inverseMass?a.body.velocity.x:0),(b.body.inverseMass?b.body.velocity.y:0)-(a.body.inverseMass?a.body.velocity.y:0),(b.body.inverseMass?b.body.velocity.z:0)-(a.body.inverseMass?a.body.velocity.z:0)};
 double h[]={a.half.x+b.half.x,a.half.y+b.half.y,a.half.z+b.half.z};
 double enter=0,exit=dt;int axis=-1;double sign=0;
 for(int i=0;i<3;++i){if(!std::isfinite(p[i])||!std::isfinite(v[i])||!std::isfinite(h[i]))throw std::overflow_error("sweep");if(v[i]==0){if(std::abs(p[i])>h[i])return {};continue;}double lo=(-h[i]-p[i])/v[i],hi=(h[i]-p[i])/v[i];if(lo>hi)std::swap(lo,hi);if(lo>=enter){enter=lo;axis=i;sign=v[i]>0?-1:1;}exit=std::min(exit,hi);if(enter>exit)return {};}
 if(axis<0){auto c=box_contact(a,b);if(c.depth>0)return BoxSweep{0,c.normal};return {};}
 double n[3]={};n[axis]=sign;return BoxSweep{enter,{n[0],n[1],n[2]}};
}
inline bool advance_box_pair(BoxBody& a,BoxBody& b,double dt,double e){
 if(&a==&b||!std::isfinite(e)||e<0||e>1)throw std::invalid_argument("pair");
 auto x=a,y=b;auto hit=sweep_boxes(x,y,dt);
 auto move=[](BoxBody& z,double t){if(z.body.inverseMass>0){z.body.position.x+=z.body.velocity.x*t;z.body.position.y+=z.body.velocity.y*t;z.body.position.z+=z.body.velocity.z*t;}validate_box(z);};
 if(hit){move(x,hit->time);move(y,hit->time);auto n=hit->normal;double w=x.body.inverseMass+y.body.inverseMass;auto vx=x.body.inverseMass?x.body.velocity:Vec{},vy=y.body.inverseMass?y.body.velocity:Vec{};double s=(vy.x-vx.x)*n.x+(vy.y-vx.y)*n.y+(vy.z-vx.z)*n.z;if(!std::isfinite(w)||!std::isfinite(s))throw std::overflow_error("impulse");if(w>0&&s<0){auto impulse=[&](BoxBody& z,double sign){double k=sign*(z.body.inverseMass/w)*s*(1+e);z.body.velocity.x+=k*n.x;z.body.velocity.y+=k*n.y;z.body.velocity.z+=k*n.z;};impulse(x,1);impulse(y,-1);}move(x,dt-hit->time);move(y,dt-hit->time);}else{move(x,dt);move(y,dt);}a=x;b=y;return hit.has_value();
}
}
