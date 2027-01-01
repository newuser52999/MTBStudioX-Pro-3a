#pragma once
#include "box.hpp"
#include "angular.hpp"
#include <array>
namespace mtbx::core {
struct OrientedBox { BoxBody box; Quaternion orientation; };
inline double ob_dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline Vec ob_cross(Vec a,Vec b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline std::array<Vec,3> ob_axes(const OrientedBox& b){
 validate_box(b.box); auto q=b.orientation;
 double n=std::hypot(std::hypot(q.w,q.x),std::hypot(q.y,q.z));
 if(!std::isfinite(n)||n==0)throw std::invalid_argument("orientation");
 q={q.w/n,q.x/n,q.y/n,q.z/n};
 return {{{1-2*(q.y*q.y+q.z*q.z),2*(q.x*q.y+q.w*q.z),2*(q.x*q.z-q.w*q.y)}, {2*(q.x*q.y-q.w*q.z),1-2*(q.x*q.x+q.z*q.z),2*(q.y*q.z+q.w*q.x)}, {2*(q.x*q.z+q.w*q.y),2*(q.y*q.z-q.w*q.x),1-2*(q.x*q.x+q.y*q.y)}}};
}
inline double ob_radius(Vec axis,const std::array<Vec,3>& a,Vec h){return std::abs(ob_dot(axis,a[0]))*h.x+std::abs(ob_dot(axis,a[1]))*h.y+std::abs(ob_dot(axis,a[2]))*h.z;}
inline Vec oriented_bounds(const OrientedBox& b){auto a=ob_axes(b);auto h=b.box.half;Vec r{ob_radius({1,0,0},a,h),ob_radius({0,1,0},a,h),ob_radius({0,0,1},a,h)};if(!finite(r))throw std::overflow_error("bounds");return r;}
// SAT: six face axes and nine edge cross products. Touching is not penetration.
inline BoxContact oriented_contact(const OrientedBox& a,const OrientedBox& b){
 auto x=ob_axes(a),y=ob_axes(b);auto p=a.box.body.position,q=b.box.body.position;Vec d{q.x-p.x,q.y-p.y,q.z-p.z};
 if(!finite(d))throw std::overflow_error("separation");
 BoxContact best{{},INFINITY};
 auto check=[&](Vec v){double n=std::hypot(v.x,v.y,v.z);if(n<1e-12)return true;v={v.x/n,v.y/n,v.z/n};double s=ob_dot(d,v);double depth=ob_radius(v,x,a.box.half)+ob_radius(v,y,b.box.half)-std::abs(s);if(!std::isfinite(depth))throw std::overflow_error("projection");if(depth<=0)return false;if(depth<best.depth)best={{s<0?-v.x:v.x,s<0?-v.y:v.y,s<0?-v.z:v.z},depth};return true;};
 for(auto v:x)if(!check(v))return {};
 for(auto v:y)if(!check(v))return {};
 for(auto u:x)for(auto v:y)if(!check(ob_cross(u,v)))return {};
 return best;
}
}
