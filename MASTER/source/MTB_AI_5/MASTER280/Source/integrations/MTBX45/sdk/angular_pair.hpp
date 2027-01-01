#pragma once
#include "tensor.hpp"
namespace mtbx::core {
// Normal points from A to B; offsets are world-space contact arms.
inline bool angular_pair(Body& a,AngularBody& wa,InverseTensor ia,Vec ra,Body& b,AngularBody& wb,InverseTensor ib,Vec rb,Vec n,double e){
 auto dot=[](Vec x,Vec y){return x.x*y.x+x.y*y.y+x.z*y.z;};
 auto add=[](Vec x,Vec y,double s=1.){return Vec{x.x+s*y.x,x.y+s*y.y,x.z+s*y.z};};
 if(!finite(n)||!finite(ra)||!finite(rb)||!finite(a.velocity)||!finite(b.velocity)||!finite(wa.velocity)||!finite(wb.velocity)||!std::isfinite(e)||e<0||e>1||!std::isfinite(a.inverseMass)||!std::isfinite(b.inverseMass)||a.inverseMass<0||b.inverseMass<0||&a==&b||&wa==&wb)throw std::invalid_argument("angular pair");
 double len=std::hypot(n.x,n.y,n.z);if(!std::isfinite(len)||len==0)throw std::invalid_argument("normal");n={n.x/len,n.y/len,n.z/len};
 auto term=[&](Body& x,AngularBody& w,InverseTensor t,Vec r){if(x.inverseMass==0)return 0.;auto c=tensor_cross(r,n);return dot(c,inverse_inertia_world(t,w.orientation,c));};
 double k=a.inverseMass+b.inverseMass+term(a,wa,ia,ra)+term(b,wb,ib,rb);
 auto va=add(a.velocity,tensor_cross(wa.velocity,ra)),vb=add(b.velocity,tensor_cross(wb.velocity,rb));double speed=dot(add(vb,va,-1),n);
 if(!std::isfinite(k)||!std::isfinite(speed))throw std::overflow_error("angular pair");
 if(k<=0||speed>=0)return false;
 double j=-(1+e)*speed/k;Vec p{j*n.x,j*n.y,j*n.z};auto ac=a,bc=b;auto aw=wa,bw=wb;
 if(a.inverseMass>0)contact_impulse(ac,aw,ia,ra,{-p.x,-p.y,-p.z});
 if(b.inverseMass>0)contact_impulse(bc,bw,ib,rb,p);
 a=ac;b=bc;wa=aw;wb=bw;return true;
}
}
