#pragma once
#include "expanded_toi.hpp"
namespace mtbx::core {
// Event-driven, fixed-orientation sphere/AABB scene. Reject unsupported shapes.
inline void step_continuous(std::vector<ExpandedBody>& bodies, ContactCache& cache, Vec gravity,double dt,double e,unsigned max_events=128){
 if(!finite(gravity)||!std::isfinite(dt)||dt<=0||dt>0.1||!std::isfinite(e)||e<0||e>1||!max_events)throw std::invalid_argument("continuous settings");
 auto next=bodies;auto contacts=cache;std::set<std::uint64_t> ids;
 auto base=[](ExpandedBody& b)->Body&{return std::visit([](auto& x)->Body&{return expanded_base(x).body;},b);};
 auto id=[](const ExpandedBody& b){return std::visit([](const auto& x){return expanded_base(x).id;},b);};
 auto vel=[](const Body& b){return b.inverseMass>0?b.velocity:Vec{};};
 for(auto& b:next){if(!std::holds_alternative<SphereBody>(b)&&!std::holds_alternative<BoxBody>(b))throw std::invalid_argument("continuous shape");if(!ids.insert(id(b)).second)throw std::invalid_argument("duplicate id");expanded_bounds(b);std::visit([&](auto& x){auto& z=expanded_base(x);auto p=z.body.position;step(z.body,z.force,gravity,dt);z.body.position=p;},b);}
 auto move=[&](double t){for(auto& b:next){auto& z=base(b);z.position=ex_add(z.position,vel(z),t);if(!finite(z.position))throw std::overflow_error("continuous move");}};
 auto contact=[](const ExpandedBody& a,const ExpandedBody& b)->BoxContact{
 if(auto s=std::get_if<SphereBody>(&a)){if(auto q=std::get_if<SphereBody>(&b)){auto d=ex_add(q->body.position,s->body.position,-1);double l=std::hypot(d.x,d.y,d.z);return {l>0?ex_add({},d,1/l):Vec{1,0,0},std::max(0.,s->radius+q->radius-l)};}return sphere_box_contact(*s,std::get<BoxBody>(b));}
 if(auto s=std::get_if<SphereBody>(&b)){auto c=sphere_box_contact(*s,std::get<BoxBody>(a));c.normal=ex_add({},c.normal,-1);return c;}return box_contact(std::get<BoxBody>(a),std::get<BoxBody>(b));};
 contacts.begin();double left=dt;unsigned events=0;
 while(left>0){std::optional<TimedCandidate> chosen;
 for(auto h:expanded_timed_candidates(next,left)){if(!h.hit.supported||!h.hit.time)continue;auto& a=base(next[h.a]);auto& b=base(next[h.b]);if(a.inverseMass+b.inverseMass==0)continue;if(*h.hit.time==0){auto c=contact(next[h.a],next[h.b]);if(c.depth<=1e-10&&ob_dot(ex_add(vel(b),vel(a),-1),c.normal)>=-1e-10)continue;}chosen=h;break;}
 if(!chosen){move(left);break;}if(events++>=max_events)throw std::runtime_error("continuous event budget");auto h=*chosen;double t=*h.hit.time;move(t);left=std::max(0.,left-t);auto& a=base(next[h.a]);auto& b=base(next[h.b]);auto c=contact(next[h.a],next[h.b]);double w=a.inverseMass+b.inverseMass;double speed=ob_dot(ex_add(vel(b),vel(a),-1),c.normal);if(!std::isfinite(w)||!std::isfinite(speed)||!finite(c.normal)||!std::isfinite(c.depth))throw std::overflow_error("continuous contact");
 if(a.inverseMass>0){a.position=ex_add(a.position,c.normal,-c.depth*(a.inverseMass/w));if(speed<0)a.velocity=ex_add(a.velocity,c.normal,speed*(1+e)*(a.inverseMass/w));}
 if(b.inverseMass>0){b.position=ex_add(b.position,c.normal,c.depth*(b.inverseMass/w));if(speed<0)b.velocity=ex_add(b.velocity,c.normal,-speed*(1+e)*(b.inverseMass/w));}
 if(!finite(a.position)||!finite(b.position)||!finite(a.velocity)||!finite(b.velocity))throw std::overflow_error("continuous response");
 contacts.touch(id(next[h.a]),id(next[h.b]));
 }
 contacts.end();bodies.swap(next);cache=std::move(contacts);
}
}
