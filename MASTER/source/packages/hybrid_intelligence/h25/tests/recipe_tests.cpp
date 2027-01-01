#include "mtbx/hi/expm1_recipe.hpp"
#include "mtbx/hi/precise_math_c.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <chrono>
using namespace mtbx::h25::recipe;
int main(){
    int count=0,failed=0;long double max_rel=0,max_abs=0;
    auto ck=[&](double x){
        ++count;double y=0;bool ok=expm1_small(x,y);
        auto r=mtb_dd_expm1({x,0});
        long double ref=static_cast<long double>(r.hi)+static_cast<long double>(r.lo);
        const long double diff=std::fabs(static_cast<long double>(y)-ref);
        const long double tol=std::max(1e-13L*std::fabs(ref),static_cast<long double>(std::numeric_limits<double>::denorm_min())*.51L);
        if(!ok||diff>tol)++failed;
        max_abs=std::max(max_abs,diff);if(ref!=0&&std::fabs(ref)>1e-300L)max_rel=std::max(max_rel,diff/std::fabs(ref));
    };
    for(int i=0;i<=8192;++i)ck(-.125+.25*static_cast<double>(i)/8192.0);
    for(int e=-1074;e<=-4;e+=7){double v=std::ldexp(1.,e);ck(v);ck(-v);}
    double sentinel=7;
    ++count;if(expm1_small(.126,sentinel)||sentinel!=7)++failed;
    ++count;if(expm1_small(std::numeric_limits<double>::quiet_NaN(),sentinel)||sentinel!=7)++failed;
    std::cout<<"Chebyshev recipe "<<count-failed<<"/"<<count<<" checks passed; sample max relative "<<max_rel<<", abs "<<max_abs<<"; "<<sizeof(expm1_coeff)<<" coefficient bytes\n";
    return failed?1:0;
}
