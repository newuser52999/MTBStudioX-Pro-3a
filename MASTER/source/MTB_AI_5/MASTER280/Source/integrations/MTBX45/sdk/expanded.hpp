#pragma once
#include "capsule.hpp"
#include "oriented_box.hpp"
namespace mtbx::core {
struct CapsuleBody { std::uint64_t id; Body body; Vec a,b; double radius; Vec force{}; };
inline Vec ex_add(Vec a,Vec b,double k=1){return {a.x+b.x*k,a.y+b.y*k,a.z+b.z*k};}
inline bool resolve_contact(Body& a,Body& b,BoxContact c,double e){
 if(&a==&b||!std::isfinite(e)||e<0||e>1)throw std::invalid_argument("response");
 auto x=a,y=b;for(auto v:{x,y})if(!finite(v.position)||!finite(v.velocity)||!std::isfinite(v.inverseMass)||v.inverseMass<0)throw std::invalid_argument("body");
 if(!finite(c.normal)||!std::isfinite(c.depth))throw std::invalid_argument("contact");
 if(c.depth<=0)return false;
 double w=x.inverseMass+y.inverseMass;if(!std::isfinite(w))throw std::overflow_error("mass");if(w==0)return true;
 double wa=x.inverseMass/w,wb=y.inverseMass/w;
 x.position=ex_add(x.position,c.normal,-c.depth*wa);y.position=ex_add(y.position,c.normal,c.depth*wb);
 double v=ob_dot(ex_add(y.velocity,x.velocity,-1),c.normal);if(!std::isfinite(v))throw std::overflow_error("speed");
 if(v<0){x.velocity=ex_add(x.velocity,c.normal,v*(1+e)*wa);y.velocity=ex_add(y.velocity,c.normal,-v*(1+e)*wb);}
 if(!finite(x.position)||!finite(y.position)||!finite(x.velocity)||!finite(y.velocity))throw std::overflow_error("response");
 a=x;b=y;return true;
}
inline bool resolve_capsule_sphere(CapsuleBody& a,SphereBody& b,double e){return resolve_contact(a.body,b.body,capsule_sphere_contact({ex_add(a.body.position,a.a),ex_add(a.body.position,a.b),a.radius},b),e);}
inline bool resolve_oriented_boxes(OrientedBox& a,OrientedBox& b,double e){return resolve_contact(a.box.body,b.box.body,oriented_contact(a,b),e);}
}
