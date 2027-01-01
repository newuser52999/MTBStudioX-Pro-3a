#pragma once
#include "expanded.hpp"
namespace mtbx::core {
inline BoxContact capsule_pair_contact(const CapsuleBody& a,const CapsuleBody& b){
 if(!finite(a.a)||!finite(a.b)||!finite(b.a)||!finite(b.b)||!finite(a.body.position)||!finite(b.body.position)||!std::isfinite(a.radius)||!std::isfinite(b.radius)||a.radius<=0||b.radius<=0)throw std::invalid_argument("capsule pair");
 Vec p=ex_add(a.body.position,a.a),q=ex_add(b.body.position,b.a),u=ex_add(a.b,a.a,-1),v=ex_add(b.b,b.a,-1),r=ex_add(p,q,-1);
 double A=ob_dot(u,u),E=ob_dot(v,v),B=ob_dot(u,v),C=ob_dot(u,r),F=ob_dot(v,r),s=0,t=0;
 if(!std::isfinite(A+E+std::abs(B)+std::abs(C)+std::abs(F)))throw std::overflow_error("segments");
 if(A>0){if(E>0){double den=A*E-B*B;if(!std::isfinite(den))throw std::overflow_error("segments");if(den>0)s=std::clamp((B*F-C*E)/den,0.0,1.0);t=(B*s+F)/E;if(t<0){t=0;s=std::clamp(-C/A,0.0,1.0);}else if(t>1){t=1;s=std::clamp((B-C)/A,0.0,1.0);}}else s=std::clamp(-C/A,0.0,1.0);}else if(E>0)t=std::clamp(F/E,0.0,1.0);
 Vec d=ex_add(ex_add(r,u,s),v,-t);double len=std::hypot(d.x,d.y,d.z),rad=a.radius+b.radius;if(!std::isfinite(len)||!std::isfinite(rad))throw std::overflow_error("contact");if(len>=rad)return {};
 if(len>0)return {{-d.x/len,-d.y/len,-d.z/len},rad-len};
 Vec n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};double l=std::hypot(n.x,n.y,n.z);if(l==0){Vec w=A>0?u:v;n=std::abs(w.x)>std::abs(w.y)?Vec{-w.z,0,w.x}:Vec{0,-w.z,w.y};l=std::hypot(n.x,n.y,n.z);}if(l==0)return {{1,0,0},rad};return {{n.x/l,n.y/l,n.z/l},rad};
}
inline bool resolve_capsule_pair(CapsuleBody& a,CapsuleBody& b,double e){return resolve_contact(a.body,b.body,capsule_pair_contact(a,b),e);}
}
