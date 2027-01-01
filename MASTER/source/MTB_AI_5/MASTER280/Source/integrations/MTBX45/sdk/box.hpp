#pragma once
#include "scene.hpp"
namespace mtbx::core {
struct BoxBody { std::uint64_t id; Body body; Vec half; Vec force{}; };
struct BoxContact { Vec normal; double depth; };
inline void validate_box(const BoxBody& b){if(!finite(b.half)||b.half.x<=0||b.half.y<=0||b.half.z<=0||!finite(b.body.position)||!finite(b.body.velocity)||!std::isfinite(b.body.inverseMass)||b.body.inverseMass<0)throw std::invalid_argument("box");}
inline BoxContact box_contact(const BoxBody& a,const BoxBody& b){
 validate_box(a);validate_box(b);
 const double d[]={b.body.position.x-a.body.position.x,b.body.position.y-a.body.position.y,b.body.position.z-a.body.position.z};
 const double h[]={a.half.x+b.half.x,a.half.y+b.half.y,a.half.z+b.half.z};
 double p[3];for(int i=0;i<3;++i){p[i]=h[i]-std::abs(d[i]);if(!std::isfinite(p[i]))throw std::overflow_error("box bounds");}
 int k=0;for(int i=1;i<3;++i)if(p[i]<p[k])k=i;
 double n[3]={};n[k]=d[k]<0?-1:1;return {{n[0],n[1],n[2]},std::max(0.0,p[k])};
}
inline bool resolve_boxes(BoxBody& a,BoxBody& b,double e){
 if(&a==&b||!std::isfinite(e)||e<0||e>1)throw std::invalid_argument("box response");
 auto c=box_contact(a,b);if(c.depth<=0)return false;
 auto x=a,y=b;double w=x.body.inverseMass+y.body.inverseMass;if(!std::isfinite(w))throw std::overflow_error("mass");if(w==0)return true;
 auto add=[](Vec& v,Vec n,double s){v.x+=n.x*s;v.y+=n.y*s;v.z+=n.z*s;};
 double wa=x.body.inverseMass/w,wb=y.body.inverseMass/w;
 add(x.body.position,c.normal,-c.depth*wa);add(y.body.position,c.normal,c.depth*wb);
 auto u=x.body.velocity,v=y.body.velocity,n=c.normal;double speed=(v.x-u.x)*n.x+(v.y-u.y)*n.y+(v.z-u.z)*n.z;
 if(!std::isfinite(speed))throw std::overflow_error("speed");
 if(speed<0){add(x.body.velocity,n,speed*(1+e)*wa);add(y.body.velocity,n,-speed*(1+e)*wb);}
 validate_box(x);validate_box(y);a=x;b=y;return true;
}
inline void step_boxes(std::vector<BoxBody>& bodies,ContactCache& cache,Vec gravity,double dt,double e,unsigned iterations=4){
 if(!finite(gravity)||!std::isfinite(dt)||dt<=0||dt>0.1||!std::isfinite(e)||e<0||e>1||iterations==0||iterations>64)throw std::invalid_argument("box scene");
 auto next=bodies;auto contacts=cache;std::set<std::uint64_t> ids;
 for(auto& b:next){validate_box(b);if(!ids.insert(b.id).second)throw std::invalid_argument("duplicate id");step(b.body,b.force,gravity,dt);}
 contacts.begin();for(unsigned k=0;k<iterations;++k)for(std::size_t i=0;i<next.size();++i)for(std::size_t j=i+1;j<next.size();++j)if(resolve_boxes(next[i],next[j],e))contacts.touch(next[i].id,next[j].id);
 contacts.end();bodies.swap(next);cache=std::move(contacts);
}
}
