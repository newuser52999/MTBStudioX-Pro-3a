#pragma once
#include "expanded_scene.hpp"
namespace mtbx::core {
// Conservative translational swept bounds; orientation remains fixed.
inline ExpandedBounds expanded_swept_bounds(const ExpandedBody& b,double dt){
 if(!std::isfinite(dt)||dt<0)throw std::invalid_argument("sweep dt");
 auto bounds=expanded_bounds(b);
 auto v=std::visit([](const auto& x){const auto& z=expanded_base(x).body;if(!finite(z.velocity)||!std::isfinite(z.inverseMass)||z.inverseMass<0)throw std::invalid_argument("sweep body");return z.inverseMass>0?z.velocity:Vec{};},b);
 Vec d{v.x*dt,v.y*dt,v.z*dt};
 bounds.lo=ex_add(bounds.lo,{std::min(0.0,d.x),std::min(0.0,d.y),std::min(0.0,d.z)});
 bounds.hi=ex_add(bounds.hi,{std::max(0.0,d.x),std::max(0.0,d.y),std::max(0.0,d.z)});
 if(!finite(bounds.lo)||!finite(bounds.hi))throw std::overflow_error("swept bounds");
 return bounds;
}
inline auto expanded_swept_candidates(const std::vector<ExpandedBody>& bodies,double dt){
 if(!std::isfinite(dt)||dt<0)throw std::invalid_argument("sweep dt");
 std::vector<ExpandedBounds> bounds;std::vector<std::size_t> order;
 for(const auto& b:bodies){order.push_back(bounds.size());bounds.push_back(expanded_swept_bounds(b,dt));}
 std::stable_sort(order.begin(),order.end(),[&](auto a,auto b){return bounds[a].lo.x<bounds[b].lo.x;});
 std::vector<std::pair<std::size_t,std::size_t>> pairs;
 for(std::size_t i=0;i<order.size();++i)for(std::size_t j=i+1;j<order.size();++j){auto a=order[i],b=order[j];const auto& x=bounds[a];const auto& y=bounds[b];if(y.lo.x>x.hi.x)break;if(x.lo.y>y.hi.y||y.lo.y>x.hi.y||x.lo.z>y.hi.z||y.lo.z>x.hi.z)continue;pairs.emplace_back(std::min(a,b),std::max(a,b));}
 std::sort(pairs.begin(),pairs.end());return pairs;
}
}
