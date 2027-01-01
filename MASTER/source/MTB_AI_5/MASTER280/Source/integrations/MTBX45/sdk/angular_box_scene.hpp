#pragma once
#include "expanded_scene.hpp"
#include "angular_pair.hpp"
namespace mtbx::core {
struct AngularSceneBox { OrientedBox shape; AngularBody angular; InverseTensor inertia; };
// Single approximate face contact, not a clipped manifold.
inline bool angular_scene_pair(AngularSceneBox& a,AngularSceneBox& b,double e){
 auto c=oriented_contact(a.shape,b.shape);if(c.depth<=0)return false;
 auto& x=a.shape.box.body;auto& y=b.shape.box.body;
 double w=x.inverseMass+y.inverseMass;if(!std::isfinite(w))throw std::overflow_error("mass");if(w==0)return true;
 auto ax=ob_axes(a.shape),ay=ob_axes(b.shape);
 auto p=ex_add(x.position,c.normal,ob_radius(c.normal,ax,a.shape.box.half));
 auto q=ex_add(y.position,c.normal,-ob_radius(c.normal,ay,b.shape.box.half));
 auto point=ex_add(p,ex_add(q,p,-1),.5);
 angular_pair(x,a.angular,a.inertia,ex_add(point,x.position,-1),y,b.angular,b.inertia,ex_add(point,y.position,-1),c.normal,e);
 x.position=ex_add(x.position,c.normal,-c.depth*x.inverseMass/w);y.position=ex_add(y.position,c.normal,c.depth*y.inverseMass/w);
 validate_box(a.shape.box);validate_box(b.shape.box);return true;
}
inline void step_angular_boxes(std::vector<AngularSceneBox>& bodies,ContactCache& cache,Vec gravity,double dt,double e,unsigned iterations=4){
 if(!finite(gravity)||!std::isfinite(dt)||dt<=0||dt>.1||!std::isfinite(e)||e<0||e>1||iterations==0||iterations>64)throw std::invalid_argument("angular scene");
 auto next=bodies;auto contacts=cache;std::set<std::uint64_t> ids;
 for(auto& b:next){auto& z=b.shape.box;validate_box(z);if(!ids.insert(z.id).second)throw std::invalid_argument("duplicate id");b.angular.orientation=b.shape.orientation;inverse_inertia_world(b.inertia,b.angular.orientation,{});if(!finite(b.angular.velocity))throw std::invalid_argument("angular velocity");step(z.body,z.force,gravity,dt);if(z.body.inverseMass>0){step_angular(b.angular,{},dt);b.shape.orientation=b.angular.orientation;}}
 contacts.begin();for(unsigned k=0;k<iterations;++k){std::vector<ExpandedBody> shapes;for(auto& b:next)shapes.emplace_back(b.shape);for(auto [i,j]:expanded_candidates(shapes))if(angular_scene_pair(next[i],next[j],e))contacts.touch(next[i].shape.box.id,next[j].shape.box.id);}contacts.end();bodies.swap(next);cache=std::move(contacts);
}
}
