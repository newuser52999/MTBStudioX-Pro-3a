#include "mtbx/hi/precise_math.hpp"
#include "mtbx/hi/precise_math_c.h"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
using namespace mtbx::hi::precise;

int main() {
    int checks=0, failures=0;
    auto ck=[&](bool ok,const char* name){++checks;if(!ok){++failures;std::cerr<<"FAIL "<<name<<'\n';}};
    const double m=std::numeric_limits<double>::max();
    const double t=std::numeric_limits<double>::denorm_min();
    const double inf=std::numeric_limits<double>::infinity();
    const double nan=std::numeric_limits<double>::quiet_NaN();
    auto positive_inf=[](DD x){return std::isinf(x.hi)&&x.hi>0&&x.lo==0;};
    ck(positive_inf(dd_expm1(710)),"expm1 overflow");
    ck(positive_inf(dd_expm1(inf)),"expm1 +inf");
    ck(dd_expm1(-inf)==DD(-1),"expm1 -inf");
    ck(std::isnan(dd_expm1(nan).hi),"expm1 nan");
    for(int i=1;i<=64;++i){
        const double x=t*static_cast<double>(i);
        ck(dd_log1p(x)==DD(x),"positive subnormal log1p");
        ck(dd_log1p(-x)==DD(-x),"negative subnormal log1p");
    }
    ck(std::isnan(dd_log1p(-1).hi),"log1p domain retained");
    ck(positive_inf(dd_hypot(m,m)),"hypot overflow canonical");
    ck(dd_hypot(t,t)==DD(t),"hypot denorm nearest");
    ck(dd_hypot(3*t,4*t)==DD(5*t),"hypot denorm exact");
    const std::array big{m,m};
    ck(positive_inf(dd_norm2(big)),"norm overflow canonical");
    const std::array tiny{3*t,4*t};
    ck(dd_norm2(tiny)==DD(5*t),"norm denorm");
    ck(positive_inf(DD(m)*DD(2)),"mul overflow canonical");
    ck((DD(t)*DD(1.5))==DD(2*t),"mul subnormal tie even");
    ck((DD(t)*DD(0.5))==DD(0),"mul half denormal tie even");
    ck((DD(t)*DD(0.75))==DD(t),"mul subnormal nearest");
    ck(std::isnan((DD(0)*DD(inf)).hi),"zero times inf");
    ck(positive_inf(DD(inf)+DD(1)),"inf plus finite");
    ck(std::isnan((DD(inf)+DD(-inf)).hi),"opposite infinities");
    const std::array sum1{m,m,-m};
    ck(sum_dd(sum1)==DD(m),"sum recover finite after overflow");
    const std::array sum2{1e300,1e100,1.,-1e300,-1e100};
    ck(sum_dd(sum2)==DD(1),"sum retain deep cancellation");
    const std::array sum3{1.,0x1p-53};
    ck(sum_dd(sum3)==DD(1.,0x1p-53),"sum ties and residual");
    const std::array sum4{m,-m,t};
    ck(sum_dd(sum4)==DD(t),"sum full range");
    const std::array sum5{inf,-inf};
    ck(std::isnan(sum_dd(sum5).hi),"sum opposing infinities");
    ck(sum_dd(std::span<const double>{})==DD(),"empty sum");
    const std::array da{m,m,1.}, db{2.,-2.,1.};
    ck(dot_dd(da,db)==DD(1),"dot intermediate overflow");
    const std::array dc{1e300,1e300}, de{1e300,-1e300};
    ck(dot_dd(dc,de)==DD(),"dot cancel unrepresentable products");
    const std::array df{t,t}, dg{0.5,0.5};
    ck(dot_dd(df,dg)==DD(t),"dot retain products below denormal");
    const std::array dh{1.}; const std::array di{2.,9.};
    ck(dot_dd(dh,di)==DD(2),"dot shorter length retained");
    const auto cs=mtb_dd_sum(sum2.data(),sum2.size());
    ck(DD(cs.hi,cs.lo)==sum_dd(sum2),"C ABI sum parity");
    const auto cd=mtb_dd_dot(da.data(),db.data(),da.size());
    ck(DD(cd.hi,cd.lo)==dot_dd(da,db),"C ABI dot parity");
    const auto cm=mtb_dd_mul({m,0},{2,0});
    ck(positive_inf(DD(cm.hi,cm.lo)),"C ABI overflow");
    const auto cl=mtb_dd_log1p({t,0});
    ck(DD(cl.hi,cl.lo)==DD(t),"C ABI subnormal");
    std::cout<<"H2.4 "<<checks-failures<<"/"<<checks<<" passed\n";
    return failures?1:0;
}
