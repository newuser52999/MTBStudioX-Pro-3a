#pragma once
#include "angular_scene.hpp"
#include "scene_ccd.hpp"
namespace mtbx::core {
inline void step_rotating_ccd(std::vector<RotatingSphere>& bodies,ContactCache& cache,Vec gravity,double dt,double e,double mu,unsigned budget=128){
 if(!finite(gravity)||!std::isfinite(dt)||dt<=0||dt>0.1||!std::isfinite(e)||e<0||e>1||!std::isfinite(mu)||mu<0||!budget)throw std::invalid_argument("CCD settings");
 auto next=bodies;auto contacts=cache;std::set<std::uint64_t> ids;
 auto vel=[](const Body& b){return b.inverseMass==0?Vec{}:b.velocity;};
 for(auto& s:next){if(!ids.insert(s.sphere.id).second||!std::isfinite(s.sphere.radius)||s.sphere.radius<=0||!finite(s.angular.velocity))throw std::invalid_argument("body");inverse_inertia_world(s.inertia,s.angular.orientation,{});auto p=s.sphere.body.position;step(s.sphere.body,s.sphere.force,gravity,dt);s.sphere.body.position=p;}
 auto advance=[&](double t){if(t==0)return;for(auto& s:next){auto& b=s.sphere.body;b.position=plus(b.position,mul(vel(b),t));if(!finite(b.position))throw std::overflow_error("advance");if(b.inverseMass>0){step_gyro(s.angular,s.inertia,{},t);}}};
 contacts.begin();double left=dt;unsigned events=0;
 while(left>0){std::vector<SphereBody> bounds;for(auto& s:next)bounds.push_back(s.sphere);std::optional<double> best;std::size_t ai=0,bi=0;
 for(auto [i,j]:swept_pairs(bounds,left)){auto& a=bounds[i];auto& b=bounds[j];if(a.body.inverseMass==0&&b.body.inverseMass==0)continue;auto u=vel(a.body),v=vel(b.body);auto d=plus(b.body.position,mul(a.body.position,-1));auto t=sphere_toi(a.body.position,u,a.radius,b.body.position,v,b.radius,left);if(!t)continue;if(*t==0&&std::hypot(d.x,d.y,d.z)>=(a.radius+b.radius)*(1-1e-12)&&dot(d,plus(v,mul(u,-1)))>=0)continue;if(!best||*t<*best){best=t;ai=i;bi=j;}}
 if(!best){advance(left);break;}if(events++>=budget)throw std::runtime_error("CCD budget");advance(*best);left-=*best;
 if(!resolve_rotating(next[ai],next[bi],e,mu))throw std::runtime_error("CCD contact precision");
 contacts.touch(next[ai].sphere.id,next[bi].sphere.id);
 }contacts.end();bodies.swap(next);cache=std::move(contacts);
}
}
