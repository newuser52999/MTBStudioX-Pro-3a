#pragma once
#include "box.hpp"
#include <variant>
namespace mtbx::core {
using MixedBody=std::variant<SphereBody,BoxBody>;
inline BoxContact sphere_box_contact(const SphereBody& s,const BoxBody& b){
 validate_box(b); if(!std::isfinite(s.radius)||s.radius<=0||!finite(s.body.position)||!finite(s.body.velocity)||!std::isfinite(s.body.inverseMass)||s.body.inverseMass<0)throw std::invalid_argument("sphere");
 Vec d{s.body.position.x-b.body.position.x,s.body.position.y-b.body.position.y,s.body.position.z-b.body.position.z};
 if(!finite(d))throw std::overflow_error("offset");
 Vec q{std::clamp(d.x,-b.half.x,b.half.x)-d.x,std::clamp(d.y,-b.half.y,b.half.y)-d.y,std::clamp(d.z,-b.half.z,b.half.z)-d.z};
 double l=std::hypot(q.x,q.y,q.z); if(!std::isfinite(l))throw std::overflow_error("distance");
 if(l>0)return {{q.x/l,q.y/l,q.z/l},std::max(0.0,s.radius-l)};
 double p[]={b.half.x-std::abs(d.x),b.half.y-std::abs(d.y),b.half.z-std::abs(d.z)}; double v[]={d.x,d.y,d.z}; int k=0;for(int i=1;i<3;++i)if(p[i]<p[k])k=i;
 double n[3]={};n[k]=v[k]<0?1:-1;double depth=s.radius+p[k];if(!std::isfinite(depth))throw std::overflow_error("depth");return {{n[0],n[1],n[2]},depth};
}
inline bool resolve_mixed(SphereBody& s,BoxBody& b,double e){
 if(!std::isfinite(e)||e<0||e>1)throw std::invalid_argument("restitution");
 auto c=sphere_box_contact(s,b);if(c.depth<=0)return false;
 auto a=s.body;
 auto z=b.body;double w=a.inverseMass+z.inverseMass;if(!std::isfinite(w))throw std::overflow_error("mass");if(w==0)return true;
 auto add=[](Vec& v,Vec n,double k){v.x+=n.x*k;v.y+=n.y*k;v.z+=n.z*k;};
 auto n=c.normal;double wa=a.inverseMass/w,wb=z.inverseMass/w;
 add(a.position,n,-c.depth*wa);add(z.position,n,c.depth*wb);double v=(z.velocity.x-a.velocity.x)*n.x+(z.velocity.y-a.velocity.y)*n.y+(z.velocity.z-a.velocity.z)*n.z;if(!std::isfinite(v))throw std::overflow_error("speed");if(v<0){add(a.velocity,n,v*(1+e)*wa);add(z.velocity,n,-v*(1+e)*wb);}
 if(!finite(a.position)||!finite(z.position)||!finite(a.velocity)||!finite(z.velocity))throw std::overflow_error("response");
 s.body=a;b.body=z;return true;
}
inline auto mixed_pairs(const std::vector<MixedBody>& bodies){
 std::vector<SphereBody> bounds;for(const auto& b:bodies)std::visit([&](const auto& x){double r;if constexpr(std::is_same_v<std::decay_t<decltype(x)>,BoxBody>){validate_box(x);r=x.half.x;}else r=x.radius;bounds.push_back({x.id,x.body,r,{}});},b);return broad_pairs(bounds);
}
inline void step_mixed(std::vector<MixedBody>& bodies,ContactCache& cache,Vec gravity,double dt,double e,unsigned iterations=4){
 if(!finite(gravity)||!std::isfinite(dt)||dt<=0||dt>0.1||!std::isfinite(e)||e<0||e>1||iterations==0||iterations>64)throw std::invalid_argument("mixed scene");
 auto next=bodies;
 auto contacts=cache;std::set<std::uint64_t> ids;
 for(auto& b:next)std::visit([&](auto& x){if(!ids.insert(x.id).second)throw std::invalid_argument("duplicate id");step(x.body,x.force,gravity,dt);},b);
 contacts.begin();for(unsigned k=0;k<iterations;++k)for(auto [i,j]:mixed_pairs(next))std::visit([&](auto& a,auto& b){using A=std::decay_t<decltype(a)>;using B=std::decay_t<decltype(b)>;bool hit;if constexpr(std::is_same_v<A,B>){if constexpr(std::is_same_v<A,BoxBody>)hit=resolve_boxes(a,b,e);else hit=resolve_spheres(a.body,a.radius,b.body,b.radius,e);}else if constexpr(std::is_same_v<A,SphereBody>)hit=resolve_mixed(a,b,e);else hit=resolve_mixed(b,a,e);if(hit)contacts.touch(a.id,b.id);},next[i],next[j]);contacts.end();bodies.swap(next);cache=std::move(contacts);
}
}
