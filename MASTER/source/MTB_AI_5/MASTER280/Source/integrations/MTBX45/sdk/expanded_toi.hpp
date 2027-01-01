#pragma once
#include "expanded_swept.hpp"
#include "box_ccd.hpp"
#include "ccd.hpp"
#include "sphere_box_toi.hpp"
namespace mtbx::core {
struct ExpandedTOI { bool supported; std::optional<double> time; };
inline ExpandedTOI expanded_toi(const ExpandedBody& a,const ExpandedBody& b,double dt){
 expanded_swept_bounds(a,dt);expanded_swept_bounds(b,dt);
 return std::visit([&](const auto& x,const auto& y)->ExpandedTOI{
 using A=std::decay_t<decltype(x)>;using B=std::decay_t<decltype(y)>;
 if constexpr(std::is_same_v<A,SphereBody>&&std::is_same_v<B,SphereBody>){auto v=[](const auto& z){return z.body.inverseMass>0?z.body.velocity:Vec{};};return {true,sphere_toi(x.body.position,v(x),x.radius,y.body.position,v(y),y.radius,dt)};}
 else if constexpr(std::is_same_v<A,BoxBody>&&std::is_same_v<B,BoxBody>){auto h=sweep_boxes(x,y,dt);return {true,h?std::optional<double>(h->time):std::nullopt};}
 else if constexpr(std::is_same_v<A,SphereBody>&&std::is_same_v<B,BoxBody>)return {true,sphere_box_toi(x,y,dt)};
 else if constexpr(std::is_same_v<A,BoxBody>&&std::is_same_v<B,SphereBody>)return {true,sphere_box_toi(y,x,dt)};
 else return {false,std::nullopt};},a,b);
}
struct TimedCandidate {std::size_t a,b; ExpandedTOI hit;};
inline std::vector<TimedCandidate> expanded_timed_candidates(const std::vector<ExpandedBody>& bodies,double dt){
 std::vector<TimedCandidate> out;for(auto [a,b]:expanded_swept_candidates(bodies,dt)){auto h=expanded_toi(bodies[a],bodies[b],dt);if(!h.supported||h.time)out.push_back({a,b,h});}
 std::stable_sort(out.begin(),out.end(),[](const auto& a,const auto& b){return a.hit.time.value_or(std::numeric_limits<double>::infinity())<b.hit.time.value_or(std::numeric_limits<double>::infinity());});return out;
}
}
