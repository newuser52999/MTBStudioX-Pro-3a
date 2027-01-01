#pragma once
#include <cmath>
#include <limits>
#ifdef MTB_CHARACTER_HM23
#include "mtb_h30_math.hpp"
#endif
namespace mtbx::character::offline {
#ifdef MTB_CHARACTER_HM23
inline double dot(const double* a,const double* b,std::size_t n) noexcept {
 namespace hm=mtb::ai::creative::h30;
 hm::Counters counts;
 hm::Scope scope(counts);
 return hm::reduce(hm::h::Operation::Dot,a,n,b);
}
#endif
inline bool valid(double length,[[maybe_unused]] double x,[[maybe_unused]] double y,[[maybe_unused]] double z) noexcept {
 if(!std::isfinite(length))return false;
#ifdef MTB_CHARACTER_HM23
 if(std::abs(length-1e-12)<=16*std::numeric_limits<double>::epsilon()*1e-12){
  const double a[]{x,y,z,1e-12},b[]{x,y,z,-1e-12};
  return dot(a,b,4)>0.;
 }
#endif
 return length>1e-12;
}
inline double rotation_dot(double native,[[maybe_unused]] const double* a,[[maybe_unused]] const double* b) noexcept {
#ifdef MTB_CHARACTER_HM23
 // Only refine the shortest-arc sign and interpolation branch for unit rotations.
 if(std::abs(native)<1e-14 || std::abs(std::abs(native)-0.9995)<1e-14){
  const double d=dot(a,b,4);
  if(std::isfinite(d))return d;
 }
#endif
 return native;
}
}
