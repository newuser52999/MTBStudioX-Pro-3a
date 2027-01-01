#include "mtbx/hi/fast_math.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>
using namespace mtbx::h25;
int main(){
    int checks=0,fail=0;auto ck=[&](bool ok,const char* name){++checks;if(!ok){++fail;std::cerr<<"FAIL "<<name<<'\n';}};
    const double a[]{1,2,3},b[]{4,5,6},x[]{.25},bad[]{-1},nan[]{std::numeric_limits<double>::quiet_NaN()},big[]{std::numeric_limits<double>::max()};
    ck(fast_rt({Operation::Sum,a,nullptr,3}).value.hi==6,"sum");
    ck(fast_rt({Operation::Dot,a,b,3}).value.hi==32,"dot");
    ck(std::fabs(fast_rt({Operation::Norm2,a,nullptr,3}).value.hi-std::sqrt(14.0))<1e-14,"norm");
    ck(fast_rt({Operation::Expm1,x,nullptr,1}).value.hi==std::expm1(.25),"exp");
    ck(fast_rt({Operation::Log1p,x,nullptr,1}).value.hi==std::log1p(.25),"log");
    ck(fast_rt({Operation::Multiply,x,x,1}).value.hi==.0625,"mul");
    ck(fast_rt({Operation::Hypot,a,b,1}).value.hi==std::hypot(1.,4.),"hypot");
    ck(fast_rt({Operation::Log1p,bad,nullptr,1}).status==Status::InvalidInput,"domain");
    ck(fast_rt({Operation::Sum,nan,nullptr,1}).status==Status::NonFinite,"nan");
    ck(fast_rt({Operation::Multiply,big,big,1}).status==Status::RangeError,"range");
    ck(fast_rt({Operation::Dot,a,nullptr,3}).status==Status::InvalidInput,"invalid");
    ck(fast_rt({Operation::Sum,nullptr,nullptr,0}).value.hi==0,"empty");
    ck(fast_rt({Operation::Sum,a,nullptr,max_rt_values+1}).status==Status::TooLarge,"bounded");
    ck(fast_rt({static_cast<Operation>(99),a,b,1}).status==Status::InvalidInput,"unknown");
    std::vector<double> v(max_rt_values,1);
    const auto r=fast_rt({Operation::Sum,v.data(),nullptr,v.size()});
    ck(r.status==Status::Approximate&&r.used==Tier::FastRT&&!r.escalated&&r.value.hi==static_cast<double>(v.size()),"max bounded");
    std::cout<<"FastRT "<<checks-fail<<"/"<<checks<<" checks passed\n";return fail?1:0;
}
