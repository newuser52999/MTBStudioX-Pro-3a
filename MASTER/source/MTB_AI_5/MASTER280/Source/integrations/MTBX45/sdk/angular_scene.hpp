#pragma once
#include "scene.hpp"
#include "gyro.hpp"
namespace mtbx::core {
struct RotatingSphere { SphereBody sphere; AngularBody angular{}; InverseTensor inertia{}; };
inline Vec mul(Vec a,double s){return {a.x*s,a.y*s,a.z*s};}
inline Vec plus(Vec a,Vec b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline double dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
// Discrete sphere contact with Coulomb tangential impulse and tensor inertia.
inline bool resolve_rotating(RotatingSphere& a,RotatingSphere& b,double e,double mu){
 if(&a==&b||!std::isfinite(mu)||mu<0)throw std::invalid_argument("friction");
 auto x=a,y=b; auto& p=x.sphere.body;auto& q=y.sphere.body;
 Vec d=plus(q.position,mul(p.position,-1)); double l=std::hypot(d.x,d.y,d.z);
 if(!resolve_spheres(p,x.sphere.radius,q,y.sphere.radius,e)){
  if(l>x.sphere.radius+y.sphere.radius)return false;
 }
 Vec n=l>0?mul(d,1/l):Vec{1,0,0};
 Vec ra=mul(n,x.sphere.radius),rb=mul(n,-y.sphere.radius);
 auto velocity=[](const RotatingSphere& s,Vec r){return s.sphere.body.inverseMass==0?Vec{}:plus(s.sphere.body.velocity,tensor_cross(s.angular.velocity,r));};
 auto relative=plus(velocity(b,rb),mul(velocity(a,ra),-1));
 double w=p.inverseMass+q.inverseMass, vn=dot(relative,n);
 if(w>0&&vn<0){
  // Recompute normal response using stationary static bodies.
  p.velocity=a.sphere.body.velocity;q.velocity=b.sphere.body.velocity;
  double j=-(1+e)*vn/w;
  Vec tangent=plus(relative,mul(n,-vn));double speed=std::hypot(tangent.x,tangent.y,tangent.z);
  Vec impulse=mul(n,j);
  if(speed>0&&mu>0){Vec t=mul(tangent,1/speed);
   auto term=[&](const RotatingSphere& s,Vec r){if(s.sphere.body.inverseMass==0)return 0.0;auto c=tensor_cross(r,t);return dot(c,inverse_inertia_world(s.inertia,s.angular.orientation,c));};
   double k=w+term(x,ra)+term(y,rb);if(!std::isfinite(k)||k<=0)throw std::overflow_error("effective mass");
   impulse=plus(impulse,mul(t,-std::min(speed/k,mu*j)));
  }
  if(p.inverseMass>0)contact_impulse(p,x.angular,x.inertia,ra,mul(impulse,-1));
  if(q.inverseMass>0)contact_impulse(q,y.angular,y.inertia,rb,impulse);
 }else{p.velocity=a.sphere.body.velocity;q.velocity=b.sphere.body.velocity;}
 a=x;b=y;return true;
}
inline void step_rotating_scene(std::vector<RotatingSphere>& bodies,ContactCache& cache,Vec gravity,double dt,double e,double mu,unsigned iterations=4){
 if(!finite(gravity)||!std::isfinite(dt)||dt<=0||dt>0.1||!std::isfinite(e)||e<0||e>1||!std::isfinite(mu)||mu<0||!iterations||iterations>64)throw std::invalid_argument("scene settings");
 auto next=bodies;auto contacts=cache;std::set<std::uint64_t> ids;
 for(auto& s:next){if(!ids.insert(s.sphere.id).second||!std::isfinite(s.sphere.radius)||s.sphere.radius<=0||!finite(s.angular.velocity))throw std::invalid_argument("body");
 inverse_inertia_world(s.inertia,s.angular.orientation,{});step(s.sphere.body,s.sphere.force,gravity,dt);
 if(s.sphere.body.inverseMass>0){step_gyro(s.angular,s.inertia,{},dt);}}
 contacts.begin();
 std::vector<SphereBody> bounds;
 bounds.reserve(next.size());
 for(unsigned k=0;k<iterations;++k){
 bounds.clear();
 for(const auto& s:next)bounds.push_back(s.sphere);
 const auto pairs=broad_pairs(bounds);
 // No response can change a body before the next search if this set is empty.
 if(pairs.empty())break;
 for(auto [i,j]:pairs)if(resolve_rotating(next[i],next[j],e,mu))contacts.touch(next[i].sphere.id,next[j].sphere.id);}
 contacts.end();bodies.swap(next);cache=std::move(contacts);
}
}
