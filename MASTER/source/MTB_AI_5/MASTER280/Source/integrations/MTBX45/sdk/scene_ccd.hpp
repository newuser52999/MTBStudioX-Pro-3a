#pragma once
#include "mtbx_pair_ranges.hpp"
#include "scene.hpp"
#include "response.hpp"
namespace mtbx::core {
// Conservative swept X intervals, sorted in original pair order.
inline std::vector<std::pair<std::size_t,std::size_t>> swept_pairs(const std::vector<SphereBody>& bodies,double dt){
 if(!std::isfinite(dt)||dt<0)throw std::invalid_argument("sweep time");
 const unsigned axis=sweep_axis(bodies);
 struct Bound{double lo,hi;std::size_t i;};std::vector<Bound> bounds;
 const double inf=std::numeric_limits<double>::infinity();
 for(std::size_t i=0;i<bodies.size();++i){const auto& s=bodies[i];double x=component(s.body.position,axis),v=s.body.inverseMass==0?0:component(s.body.velocity,axis);
 if(!std::isfinite(x)||!std::isfinite(v)||!std::isfinite(s.radius)||s.radius<=0)throw std::invalid_argument("sweep bounds");
 double end=std::fma(v,dt,x);double lo=std::nextafter(std::min(x,std::nextafter(end,-inf))-s.radius,-inf),hi=std::nextafter(std::max(x,std::nextafter(end,inf))+s.radius,inf);
 if(!std::isfinite(lo)||!std::isfinite(hi))throw std::overflow_error("sweep bounds");
 bounds.push_back({lo,hi,i});}
 std::sort(bounds.begin(),bounds.end(),[](auto a,auto b){return a.lo<b.lo||(a.lo==b.lo&&a.i<b.i);});
 return sorted_pairs(bounds);
}
// Event-ordered linear sphere sweeps. Transactional; bounded event count.
inline void step_scene_ccd(std::vector<SphereBody>& bodies, ContactCache& cache, Vec gravity,double dt,double e,unsigned maxEvents=128){
 if(!finite(gravity)||!std::isfinite(dt)||dt<=0||dt>0.1||!std::isfinite(e)||e<0||e>1||!maxEvents)throw std::invalid_argument("CCD settings");
 auto next=bodies; auto contacts=cache; std::set<std::uint64_t> ids;
 auto vel=[](const Body& b){return b.inverseMass==0?Vec{}:b.velocity;};
 for(auto& s:next){if(!ids.insert(s.id).second||!std::isfinite(s.radius)||s.radius<=0)throw std::invalid_argument("sphere identity or radius"); auto p=s.body.position;step(s.body,s.force,gravity,dt);s.body.position=p;}
 auto advance=[&](double t){for(auto& s:next){auto v=vel(s.body);auto& p=s.body.position;p={p.x+v.x*t,p.y+v.y*t,p.z+v.z*t};if(!finite(p))throw std::overflow_error("CCD advance");}};
 contacts.begin(); double remaining=dt; unsigned events=0;
 while(remaining>0){std::optional<double> earliest;std::size_t ai=0,bi=0;
 for(auto [i,j]:swept_pairs(next,remaining)){auto& a=next[i];auto& b=next[j];if(a.body.inverseMass==0&&b.body.inverseMass==0)continue;
 auto u=vel(a.body),v=vel(b.body);auto p=a.body.position,q=b.body.position;
 auto t=sphere_toi(p,u,a.radius,q,v,b.radius,remaining);if(!t)continue;
 if(*t==0){double d=std::hypot(q.x-p.x,q.y-p.y,q.z-p.z);double closing=(q.x-p.x)*(v.x-u.x)+(q.y-p.y)*(v.y-u.y)+(q.z-p.z)*(v.z-u.z);if(d>= (a.radius+b.radius)*(1-1e-12)&&closing>=0)continue;}
 if(!earliest||*t<*earliest){earliest=t;ai=i;bi=j;}}
 if(!earliest){advance(remaining);break;}
 if(events++>=maxEvents)throw std::runtime_error("CCD event budget exceeded");
 advance(*earliest);remaining-=*earliest;auto& a=next[ai];auto& b=next[bi];
 // Resolve at contact without advancing the pair independently of the scene.
 if(!step_swept_pair(a.body,a.radius,b.body,b.radius,0,e)){
 // Roundoff may leave a tiny gap at the computed impact; reject rather than tunnel.
 throw std::runtime_error("CCD contact precision");}
 contacts.touch(a.id,b.id);
 }
 contacts.end();bodies.swap(next);cache=std::move(contacts);
}
}
