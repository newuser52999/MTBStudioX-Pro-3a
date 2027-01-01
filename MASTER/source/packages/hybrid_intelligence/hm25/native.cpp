#include "shared/hm25.hpp"
#include <iostream>
#include <stdexcept>
using namespace mtb::hm25;
int main(){
 int tests=0;
 auto check=[&](bool yes){if(!yes)throw std::runtime_error("native test "+std::to_string(tests+1));++tests;};
 double a[]={3,4},b[]={4,3},cancel[]={1e16,1,-1e16},tiny=1e-200;
 auto verify=[&](Operation op,double expected,std::size_t n){
   Request r{op,a,b,n};
   for(bool rt:{true,false}){
     auto y=evaluate(r,rt);
     check(y.usable() && std::abs(y.value.hi-expected)<1e-12 && (!rt || y.used==Tier::FastRT));
   }
 };
 verify(Operation::Sum,7,2);verify(Operation::Dot,24,2);verify(Operation::Norm2,5,2);
 verify(Operation::Hypot,5,1);verify(Operation::Multiply,12,1);
 verify(Operation::Log1p,std::log(4.),1);verify(Operation::Expm1,std::exp(3.)-1,1);
 auto y=evaluate({Operation::Sum,cancel,nullptr,3});
 check(y.usable() && y.value.hi==1);
 for(auto op:{Operation::Multiply,Operation::Dot}){
    Request r{op,&tiny,&tiny,1};
    auto old=route(r,{Tier::Guarded,false,true,1e-13});
    auto updated=evaluate(r);
    std::cout<<"tiny "<<(op==Operation::Dot?"dot":"multiply")<<" baseline usable="<<old.usable()<<" hi="<<old.value.hi<<" experimental usable="<<updated.usable()<<"\n";
    check(!updated.usable());
    check(evaluate(r,true).status==Status::RangeError);
 }
 check(!evaluate({Operation::Sum,nullptr,nullptr,1}).usable());
 check(!evaluate({Operation::Sum,a,nullptr,2},false,-1).usable());
 double nan=NAN;
 check(!evaluate({Operation::Norm2,&nan,nullptr,1}).usable());
 std::cout<<tests<<" native checks passed\n";
}
