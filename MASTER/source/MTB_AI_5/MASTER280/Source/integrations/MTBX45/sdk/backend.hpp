#pragma once
#include "rotating_ccd.hpp"
namespace mtbx::core {
enum class Backend { V1, V2Pro, V3Evolution };
struct BackendSettings { Backend backend=Backend::V1; double restitution=0, friction=0; unsigned iterations=4, budget=128; };
inline void step_backend(std::vector<RotatingSphere>& bodies, ContactCache& cache, Vec gravity,double dt,const BackendSettings& s){
 if(!std::isfinite(s.friction)||s.friction<0)throw std::invalid_argument("friction");
 switch(s.backend){
 case Backend::V1: {
  std::vector<SphereBody> linear; linear.reserve(bodies.size()); for(const auto& b:bodies)linear.push_back(b.sphere);
  step_scene(linear,cache,gravity,dt,s.restitution,s.iterations);
  for(std::size_t i=0;i<bodies.size();++i)bodies[i].sphere=linear[i];
  return;
 }
 case Backend::V2Pro: step_rotating_scene(bodies,cache,gravity,dt,s.restitution,s.friction,s.iterations);return;
 case Backend::V3Evolution: step_rotating_ccd(bodies,cache,gravity,dt,s.restitution,s.friction,s.budget);return;
 }
 throw std::invalid_argument("unknown backend");
}
}
