#include "mtbx/hi/mtb_math_router.hpp"
#include "mtbx/hi/precise_math_c.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <vector>
using namespace mtbx::h25;
int main(){
    int checks=0,fail=0;auto ck=[&](bool ok,const char* name){++checks;if(!ok){++fail;if(fail<20)std::cerr<<"FAIL "<<name<<'\n';}};
    const Policy rt{Tier::FastRT,true,false,1e-13},guard{Tier::Guarded,false,false,1e-13},
      escalate{Tier::Guarded,false,true,1e-13},exact{Tier::ExactDD,false,true,1e-25};
    const double a[]{1,2,3},b[]{4,5,6},huge[]{std::numeric_limits<double>::max(),std::numeric_limits<double>::max(),-std::numeric_limits<double>::max()},
        cancel[]{1e300,1e100,1.,-1e300,-1e100}, sub[]{std::numeric_limits<double>::denorm_min()},
        bigdot[]{std::numeric_limits<double>::max(),std::numeric_limits<double>::max(),1}, prod[]{2,-2,1};
    ck(route({Operation::Sum,a,nullptr,3},rt).status==Status::Approximate,"rt route");
    for(auto t:{Tier::ExactDD,Tier::Guarded})ck(route({Operation::Sum,a,nullptr,3},{t,true,true,1e-13}).status==Status::TierForbidden,"rt blocks");
    ck(route({Operation::Sum,a,nullptr,3},{Tier::ExactDD,false,false,1e-25}).status==Status::TierForbidden,"exact permission");
    ck(route({Operation::Sum,a,nullptr,3},guard).status==Status::EstimateAccepted,"guard route");
    ck(route({Operation::Sum,cancel,nullptr,5},guard).status==Status::NeedsOffline,"cancel defer");
    auto c=route({Operation::Sum,cancel,nullptr,5},escalate);
    ck(c.escalated&&c.used==Tier::ExactDD&&c.value.hi==1&&c.status==Status::ExactReference,"cancel exact");
    auto h=route({Operation::Sum,huge,nullptr,3},escalate);
    ck(h.escalated&&h.value.hi==huge[0],"sum overflow cancel");
    auto d=route({Operation::Dot,bigdot,prod,3},escalate);
    ck(d.escalated&&d.value.hi==1,"dot overflow cancel");
    auto q=route({Operation::Log1p,sub,nullptr,1},exact);
    ck(q.status==Status::ExactReference&&q.value.hi==sub[0],"subnormal log");
    ck(route({Operation::Dot,a,b,3},guard).value.hi==32,"ordinary dot");
    ck(route({Operation::Norm2,a,nullptr,3},guard).usable(),"guard norm");
    ck(route({Operation::Sum,a,nullptr,3},{Tier::Guarded,false,false,1e-30}).status==Status::NeedsOffline,"precision budget");
    ck(route({Operation::Sum,a,nullptr,3},{Tier::Guarded,false,true,-1}).status==Status::InvalidInput,"invalid tolerance");
    ck(route({Operation::Sum,a,nullptr,max_offline_values+1},exact).status==Status::TooLarge,"offline cap");
    ck(route({Operation::Dot,a,nullptr,3},exact).status==Status::InvalidInput,"bad input");
    const double bad[]{-1},nn[]{std::numeric_limits<double>::infinity()};
    ck(route({Operation::Log1p,bad,nullptr,1},exact).status==Status::InvalidInput,"domain");
    ck(route({Operation::Sum,nn,nullptr,1},exact).status==Status::NonFinite,"finite contract");
    ck(route({Operation::Sum,nullptr,nullptr,0},exact).status==Status::ExactReference,"empty");
    std::mt19937_64 rng(20261228);std::uniform_real_distribution<double> dist(-100,100);
    std::vector<double> v(32),w(32);
    std::size_t accepted=0;
    for(int k=0;k<2000;++k){
        for(auto& x:v)x=dist(rng);
        for(auto& x:w)x=dist(rng);
        for(auto op:{Operation::Sum,Operation::Dot,Operation::Norm2}){
            Request r{op,v.data(),w.data(),v.size()};
            auto e=route(r,exact);mtb_dd want{};
            if(op==Operation::Sum)want=mtb_dd_sum(v.data(),v.size());
            else if(op==Operation::Dot)want=mtb_dd_dot(v.data(),w.data(),v.size());
            else want=mtb_dd_norm2(v.data(),v.size());
            ck(e.status==Status::ExactReference&&e.value.hi==want.hi&&e.value.lo==want.lo,"exact ABI equality");
            auto g=route(r,guard);
            if(g.status==Status::EstimateAccepted){
                ++accepted;const long double ref=static_cast<long double>(want.hi)+static_cast<long double>(want.lo);
                const long double diff=std::fabs(static_cast<long double>(g.value.hi)-ref);
                ck(diff<=1e-13L*std::fabs(ref),"guard accepted error");
            }else ck(g.status==Status::NeedsOffline,"guard deferral");
        }
        const Request scalars[]={{Operation::Expm1,v.data(),nullptr,1},{Operation::Log1p,&a[0],nullptr,1},
            {Operation::Hypot,v.data(),w.data(),1},{Operation::Multiply,v.data(),w.data(),1}};
        const mtb_dd expected[]={mtb_dd_expm1({v[0],0}),mtb_dd_log1p({a[0],0}),
            mtb_dd_hypot({v[0],0},{w[0],0}),mtb_dd_mul({v[0],0},{w[0],0})};
        for(std::size_t i=0;i<4;++i){auto e=route(scalars[i],exact);ck(e.value.hi==expected[i].hi&&e.value.lo==expected[i].lo&&e.usable(),"scalar parity");}
    }
    ck(accepted>5000,"guard useful");
    std::cout<<"Router "<<checks-fail<<"/"<<checks<<" checks passed; guarded accepted "<<accepted<<"/6000\n";
    return fail?1:0;
}
