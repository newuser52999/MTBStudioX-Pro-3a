#pragma once
#include <array>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#include "intelligence/radeon_uma.hpp"

namespace studio120 {
namespace gpu=mtb::ai::v2::gpu;
struct Frames {
    struct Pair {double cpu,gpu;};
    std::array<Pair,600> data{};
    std::uint64_t revision=0;
    size_t count=0;
    void reset(){count=0;revision=0;}
    bool add(std::uint64_t id,double cpu,double device){
        if(!id||id==revision||!std::isfinite(cpu)||cpu<=0||!std::isfinite(device)||device<=0)return false;
        if(id<revision)reset();
        revision=id;
        data[count++%data.size()]={cpu,device};
        return true;
    }
    size_t size()const{return (std::min)(count,data.size());}
    double percentile(unsigned q,bool device)const{
        if(!size()||!q||q>100)return 0;
        std::vector<double> values;
        for(size_t i=0;i<size();++i)values.push_back(device?data[i].gpu:data[i].cpu);
        auto at=values.begin()+((values.size()*q+99)/100-1);
        std::nth_element(values.begin(),at,values.end());
        return *at;
    }
};
inline bool brief(const std::string& text){
    return text.size()<=512&&text.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ,.-_#+")==std::string::npos;
}
inline unsigned preview_divisor(const gpu::UmaMemory& memory,unsigned w,unsigned h){
    if(!w||!h||w>16384||h>16384)return 0;
    for(unsigned d:{1u,2u,4u,8u}){
        const auto x=(w+d-1)/d,y=(h+d-1)/d;
        if(memory.permits(gpu::uma_preview_bytes(x,y),4ull*x*y))return d;
    }
    return 0;
}
}
