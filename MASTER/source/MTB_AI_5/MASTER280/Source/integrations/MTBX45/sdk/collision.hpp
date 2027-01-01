#pragma once
#include "mtbx.hpp"
namespace mtbx::core {
// Discrete sphere contact, frictionless, no angular response.
inline bool resolve_spheres(Body& a, double ra, Body& b, double rb, double e){
 if(&a==&b || !finite(a.position)||!finite(b.position)||!finite(a.velocity)||!finite(b.velocity)||!std::isfinite(ra)||!std::isfinite(rb)||ra<=0||rb<=0||!std::isfinite(e)||e<0||e>1||!std::isfinite(a.inverseMass)||!std::isfinite(b.inverseMass)||a.inverseMass<0||b.inverseMass<0) throw std::invalid_argument("invalid sphere contact");
 Vec d{b.position.x-a.position.x,b.position.y-a.position.y,b.position.z-a.position.z};
 double l=std::hypot(d.x,d.y,d.z), r=ra+rb, w=a.inverseMass+b.inverseMass;
 if(!std::isfinite(l)||!std::isfinite(r)||!std::isfinite(w))throw std::overflow_error("contact overflow");
 if(l>=r)return false;
 if(w==0)return true;
 Vec n=l>0?Vec{d.x/l,d.y/l,d.z/l}:Vec{1,0,0};
 Body x=a,y=b;
 auto add=[](Vec& v,Vec q,double s){v.x+=q.x*s;v.y+=q.y*s;v.z+=q.z*s;};
 double wa=a.inverseMass/w, wb=b.inverseMass/w;
 add(x.position,n,-(r-l)*wa);add(y.position,n,(r-l)*wb);
 double v=(b.velocity.x-a.velocity.x)*n.x+(b.velocity.y-a.velocity.y)*n.y+(b.velocity.z-a.velocity.z)*n.z;
 if(!std::isfinite(v))throw std::overflow_error("velocity overflow");
 if(v<0){add(x.velocity,n,v*(1+e)*wa);add(y.velocity,n,-v*(1+e)*wb);}
 if(!finite(x.position)||!finite(y.position)||!finite(x.velocity)||!finite(y.velocity))throw std::overflow_error("contact overflow");
 a=x;b=y;return true;
}
}
