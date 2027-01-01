#pragma once
#include "mtbx_pair_ranges.hpp"
#include "collision.hpp"
#include "contacts.hpp"
#include <vector>
#include <set>
#include <algorithm>
#include <limits>
namespace mtbx::core {
struct SphereBody { std::uint64_t id; Body body; double radius; Vec force{}; };
// Conservative sweep along X, rebuilt each solver iteration.
inline std::vector<std::pair<std::size_t,std::size_t>> broad_pairs(const std::vector<SphereBody>& bodies){
 const unsigned axis=sweep_axis(bodies);
 struct Bound {double lo,hi;std::size_t i;};
 std::vector<Bound> bounds; bounds.reserve(bodies.size());
 for(std::size_t i=0;i<bodies.size();++i){const auto& s=bodies[i];
  if(!finite(s.body.position)||!std::isfinite(s.radius)||s.radius<=0)throw std::invalid_argument("invalid bounds");
  double lo=component(s.body.position,axis)-s.radius,hi=component(s.body.position,axis)+s.radius;
  if(!std::isfinite(lo)||!std::isfinite(hi))throw std::overflow_error("bounds overflow");
  bounds.push_back({std::nextafter(lo,-std::numeric_limits<double>::infinity()),std::nextafter(hi,std::numeric_limits<double>::infinity()),i});
 }
 std::sort(bounds.begin(),bounds.end(),[](auto a,auto b){return a.lo<b.lo||(a.lo==b.lo&&a.i<b.i);});
 return sorted_pairs(bounds);
}
// Discrete, deterministic pair iteration in supplied order; transactional update.
inline void step_scene(std::vector<SphereBody>& bodies, ContactCache& cache, Vec gravity, double dt, double restitution, unsigned iterations=4){
 if(!finite(gravity)||!std::isfinite(dt)||dt<=0||dt>0.1||!std::isfinite(restitution)||restitution<0||restitution>1||iterations==0||iterations>64)throw std::invalid_argument("scene settings");
 auto next=bodies; auto contacts=cache; std::set<std::uint64_t> ids;
 for(auto& s:next){if(!ids.insert(s.id).second||!std::isfinite(s.radius)||s.radius<=0)throw std::invalid_argument("sphere identity or radius");step(s.body,s.force,gravity,dt);}
 contacts.begin();
 for(unsigned k=0;k<iterations;++k)for(auto [i,j]:broad_pairs(next)){auto& a=next[i];auto& b=next[j];if(resolve_spheres(a.body,a.radius,b.body,b.radius,restitution))contacts.touch(a.id,b.id);}
 contacts.end(); bodies.swap(next); cache=std::move(contacts);
}
}
