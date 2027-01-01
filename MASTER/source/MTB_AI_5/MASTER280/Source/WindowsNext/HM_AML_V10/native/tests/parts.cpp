#include "mtb/mod01_high_precision.hpp"
#include <cstdio>
int main(){
 using namespace mtb::math::mod01;
 for(double x:{2.,1.,-709.,709.,0.125,100.,1e-300,1e-320}){
   dd v=x==2.?sqrt(dd(x)):x<=1. && x>0. && x!=1.?log(dd(x)):exp(dd(x));
   std::printf("%a %a %a\n",x,v.hi,v.lo);
 }
}
