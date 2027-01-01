#pragma once
#include "../../../packages/character_generation/patch38/include/mtbx/character/game_space.hpp"
#include <array>
#include <optional>
namespace mtb::world {
// A sparse octree address, one integer per axis. An axis spans 1024 units
// per root as in game_space. Never collapse a root and offset into one float.
struct RefinedPosition {
    using Axis=mtbx::character::game_ai::Axis;
    std::array<std::int64_t,3> root{};
    std::array<std::uint64_t,3> index{};
    unsigned level{};
    bool valid() const noexcept {
        if(level>52)return false; // exact half-cell centres through depth 52
        auto n=std::uint64_t{1}<<level;
        return index[0]<n && index[1]<n && index[2]<n;
    }
    std::optional<RefinedPosition> child(unsigned octant) const noexcept {
        if(!valid() || level==52 || octant>=8)return {};
        auto c=*this;
        for(unsigned a=0;a<3;++a)c.index[a]=index[a]*2+((octant>>a)&1u);
        ++c.level;
        return c;
    }
    std::optional<std::array<Axis,3>> center() const noexcept {
        if(!valid())return {};
        std::array<Axis,3> axes{};
        for(unsigned a=0;a<3;++a)
            axes[a]={root[a],std::ldexp(static_cast<double>(index[a])+0.5,10-static_cast<int>(level))};
        return axes;
    }
    std::optional<std::array<double,3>> relative_to(const RefinedPosition& origin) const noexcept {
        auto p=center(),o=origin.center();
        if(!p||!o)return {};
        std::array<double,3> v{};
        for(unsigned a=0;a<3;++a){
            auto d=delta((*p)[a],(*o)[a]);
            if(!d)return {};
            v[a]=*d;
        }
        return v;
    }
};
}
