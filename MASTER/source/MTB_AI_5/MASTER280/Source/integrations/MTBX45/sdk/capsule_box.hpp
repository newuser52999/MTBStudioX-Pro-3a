#pragma once
#include "capsule_pair.hpp"
namespace mtbx::core {
inline BoxContact capsule_box_contact(const CapsuleBody& a,const BoxBody& b){
 validate_box(b);if(!finite(a.a)||!finite(a.b)||!finite(a.body.position)||!std::isfinite(a.radius)||a.radius<=0)throw std::invalid_argument("capsule");
 Vec p=ex_add(ex_add(a.body.position,b.body.position,-1),a.a),d=ex_add(a.b,a.a,-1);if(!finite(p)||!finite(d))throw std::overflow_error("segment");
 double x[]={p.x,p.y,p.z},v[]={d.x,d.y,d.z},h[]={b.half.x,b.half.y,b.half.z};
 std::vector<double> cuts{0,1};for(int i=0;i<3;++i)if(v[i]!=0)for(double s:{-1.,1.}){double t=(s*h[i]-x[i])/v[i];if(t>0&&t<1)cuts.push_back(t);}std::sort(cuts.begin(),cuts.end());
 double best=std::numeric_limits<double>::infinity();Vec delta{};
 auto eval=[&](double t){double q[3];for(int i=0;i<3;++i){double z=x[i]+v[i]*t;q[i]=std::clamp(z,-h[i],h[i])-z;}double l=std::hypot(q[0],q[1],q[2]);if(l<best){best=l;delta={q[0],q[1],q[2]};}};
 for(std::size_t k=1;k<cuts.size();++k){double lo=cuts[k-1],hi=cuts[k],m=(lo+hi)*0.5,A=0,B=0;for(int i=0;i<3;++i){double z=x[i]+v[i]*m;if(z<-h[i]||z>h[i]){A+=v[i]*v[i];B+=v[i]*(x[i]-std::clamp(z,-h[i],h[i]));}}if(!std::isfinite(A)||!std::isfinite(B))throw std::overflow_error("segment");eval(lo);eval(hi);if(A>0)eval(std::clamp(-B/A,lo,hi));}
 if(!std::isfinite(best))throw std::overflow_error("distance");
 if(best>=a.radius)return {};
 if(best>0)return {{delta.x/best,delta.y/best,delta.z/best},a.radius-best};
 // Intersecting centerline: choose a conservative separating translation along a box axis.
 double depth=std::numeric_limits<double>::infinity();Vec n{};for(int i=0;i<3;++i){double end=x[i]+v[i];double pos=h[i]-std::min(x[i],end)+a.radius,neg=h[i]+std::max(x[i],end)+a.radius;for(int s:{-1,1}){double z=s<0?pos:neg;if(z<depth){depth=z;n={};if(i==0)n.x=s;if(i==1)n.y=s;if(i==2)n.z=s;}}}if(!std::isfinite(depth))throw std::overflow_error("depth");return {n,depth};
}
inline bool resolve_capsule_box(CapsuleBody& a,BoxBody& b,double e){return resolve_contact(a.body,b.body,capsule_box_contact(a,b),e);}
}
