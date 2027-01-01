#include "mtb/mod02_interval.hpp"
#include <cstdio>
int main(){
 using namespace mtb::math::mod02;
 auto x=sin(Interval(6283185307181.157,6283185307181.158));
 std::printf("upper=%.17g\n",x.hi);
 auto y=sin(Interval(-6283185307181.158,-6283185307181.157));
 auto z=sin(Interval(0.,0.1));
 return x.contains(1.) && y.contains(-1.) && z.contains(0.) && z.hi<0.11
    && sin(Interval(2.,1.)).is_empty() && sin(Interval::entire()).contains(Interval(-1.,1.)) ? 0:1;
}
