#include "geometry.hpp"
#include <cmath>
#include <iostream>
int main(){
 for(double s:{1e-300,1e-200,1.,1e200,1e300}){
  const auto a=mtb::physics45::advanced::norm({3*s,4*s,0});
  if(!std::isfinite(a)||std::abs(a/s-5)>1e-13)return 1;
 }
 std::cout<<"5 MTBX norm checks passed\n";
}
