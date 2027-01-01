#include "mtbx/hi/mtb_math_router.hpp"
#include "mtbx/hi/expm1_recipe.hpp"
#include <cmath>
#include <array>
#include <chrono>
#include <iostream>
using namespace mtbx::h25;
int main(){
    std::array<double,256> a{},b{};
    for(std::size_t i=0;i<a.size();++i){a[i]=.25+static_cast<double>(i)/256.;b[i]=1.+static_cast<double>(i)/512.;}
    const Request r{Operation::Dot,a.data(),b.data(),a.size()};volatile double sink=0;
    for(auto t:{Tier::FastRT,Tier::Guarded,Tier::ExactDD}){
        const Policy p{t,t==Tier::FastRT,t==Tier::ExactDD,1e-13};
        auto start=std::chrono::steady_clock::now();
        constexpr int n=30000;
        for(int i=0;i<n;++i){auto v=route(r,p);if(!v.usable())return 1;sink=sink+v.value.hi;}
        const auto micro=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/n;
        std::cout<<static_cast<int>(t)<<" "<<micro<<" us per dot256\n";
    }
    for(int variant=0;variant<3;++variant){
        auto start=std::chrono::steady_clock::now();
        constexpr int n=200000;
        for(int i=0;i<n;++i){
            const double x=(static_cast<double>(i%257)-128.0)/1024.0;
            double y=0;
            if(variant==0)y=std::expm1(x);
            else if(variant==1){if(!recipe::expm1_small(x,y))return 1;}
            else {auto v=route({Operation::Expm1,&x,nullptr,1},{Tier::ExactDD,false,true,1e-25});if(!v.usable())return 1;y=v.value.hi;}
            sink=sink+y;
        }
        auto ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/n;
        std::cout<<"expm1 "<<variant<<" "<<ns<<" ns per call\n";
    }
    std::cerr<<sink<<'\n';
}
