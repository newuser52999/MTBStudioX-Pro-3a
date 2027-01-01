// SPDX-License-Identifier: Apache-2.0
// Adapted from supplied scalar traits.
#pragma once
#include "mtb/mod01_high_precision.hpp"
#include <sstream>
#include <iomanip>
#include <locale>
namespace mtb::math::core {
using mod01::dd;
inline dd dd_atan(const dd& x){
 if(x.hi==0 && x.lo==0)return dd(0);
 if(mod01::abs(x)>dd(1))return (x.hi>0?mod01::kPiDD*0.5:-mod01::kPiDD*0.5)-dd_atan(dd(1)/x);
 dd y(std::atan(x.to_double()));
 for(int i=0;i<3;++i){dd s,c;mod01::sincos(y,s,c);y=y-(s-x*c)/(c+x*s);}
 return y;
}
inline dd dd_atan2(dd y,dd x){
 if(x==dd(0))return y==dd(0)?dd(0):mod01::kPiDD*(y>dd(0)?0.5:-0.5);
 if(mod01::abs(y)>mod01::abs(x))return mod01::kPiDD*(y>dd(0)?0.5:-0.5)-dd_atan(x/y);
 dd a=dd_atan(y/x);
 return x>dd(0)?a:(y>=dd(0)?a+mod01::kPiDD:a-mod01::kPiDD);
}
inline dd dd_acos(dd x){
 if(x>=dd(1))return dd(0);
 if(x<=dd(-1))return mod01::kPiDD;
 return dd_atan2(mod01::sqrt((dd(1)-x)*(dd(1)+x)),x);
}
template<class T> struct ScalarTraits;
template<> struct ScalarTraits<double>{
 static constexpr bool is_dd=false;
 static constexpr double pi(){return 3.141592653589793;}
 static constexpr double eps(){return std::numeric_limits<double>::epsilon();}
 static constexpr double from(double v){return v;}
 static double to_double(double v){return v;}
 static void sincos(double x,double&s,double&c){s=std::sin(x);c=std::cos(x);}
 static double atan2(double y,double x){return std::atan2(y,x);}
 static double pow(double x,double y){return std::pow(x,y);}
 static double acos(double x){return std::acos(std::clamp(x,-1.,1.));}
 static bool is_finite(double x){return std::isfinite(x);}
 static double abs(double x){return std::abs(x);}
 static double sqrt(double x){return std::sqrt(x);}
 static double exp(double x){return std::exp(x);}
 static double log(double x){return std::log(x);}
 static double sin(double x){return std::sin(x);}
 static double cos(double x){return std::cos(x);}
};
template<> struct ScalarTraits<dd>{
 static constexpr bool is_dd=true;
 static constexpr dd pi(){return mod01::kPiDD;}
 static constexpr dd eps(){return dd(0x1p-104);}
 static constexpr dd from(double v){return dd(v);}
 static double to_double(dd v){return v.to_double();}
 static void sincos(dd x,dd&s,dd&c){mod01::sincos(x,s,c);}
 static dd atan2(dd y,dd x){return dd_atan2(y,x);}
 static dd pow(dd x,dd y){
  if(x<=dd(0))return dd(std::pow(x.to_double(),y.to_double()));
  return mod01::exp(y*mod01::log(x));
 }
 static dd acos(dd x){return dd_acos(x);}
 static bool is_finite(dd x){return std::isfinite(x.hi)&&std::isfinite(x.lo);}
 static dd abs(dd x){return mod01::abs(x);}
 static dd sqrt(dd x){return mod01::sqrt(x);}
 static dd exp(dd x){return mod01::exp(x);}
 static dd log(dd x){return mod01::log(x);}
 static dd sin(dd x){return mod01::sin(x);}
 static dd cos(dd x){return mod01::cos(x);}
};
inline std::string dd_pair_json(dd x){
 std::ostringstream s;s.imbue(std::locale::classic());
 s<<std::setprecision(17)<<"["<<x.hi<<","<<x.lo<<"]";return s.str();
}
}
