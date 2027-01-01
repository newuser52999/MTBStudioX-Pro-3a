#include "mtbx/character/game_ai.hpp"
#include <iostream>
#include <limits>
using namespace mtbx::character;
using namespace mtbx::character::game_ai;
#define CHECK(x) do { if (!(x)) {std::cerr<<"failed line "<<__LINE__<<'\n';return 1;} } while(false)
int main() {
    const auto rig=mtbx::procgen::generate_humanoid_rig({}).rig;
    LocomotionMotionSet set;
    std::string error;
    CHECK(build_locomotion_motion_set(rig,default_locomotion_clips(),60,set,error));
    const auto hi=std::numeric_limits<std::int64_t>::max();
    const auto lo=std::numeric_limits<std::int64_t>::min();
    CHECK(!delta({hi,0},{lo,0}) && !delta({lo,0},{hi,0}));
    CHECK(!delta({0,1024},{0,0}));
    CHECK(delta({-1,1023.75},{0,0})==-.25);
    CHECK(delta({0,0},{-1,1023.75})==.25);
    for (auto base : {lo, std::int64_t(-1), hi-1}) {
        Point root{{base,1023.75},{base,0}};
        std::array<Waypoint,3> path{};
        for (std::size_t j=0;j<3;++j)
            path[j]={{{base+1,0.25+0.5*double(j)},root.z},{1e300,0}};
        for (const auto& pose:set.features) {
            auto q=query(pose,root,{1e-300,0},path);
            auto expected=locomotion_query(pose,1.5);
            CHECK(q && *q==expected);
            const auto r=set.database.search(*q);
            CHECK(r.found && r.frame==set.database.search(expected).frame);
        }
        CHECK(!query({},root,{0,0},path));
        path[1].forward.z=std::numeric_limits<double>::infinity();
        CHECK(!query({},root,{1,0},path));
    }
    const float ref[]{1,2}, ok[]{1.01F,2}, bad[]{2,1}, tie[]{1,1};
    CHECK(agrees(ref,ok,.02F) && !agrees(ref,bad,2) && !agrees(tie,tie,0));
    CHECK(!agrees(ref,ok,.001F) && !agrees(ref,{},1));
    int ties=0;
    for (int base:{0,10000,100000,1000000,10000000})
        for(int i=0;i<10000;++i) {
            double x=base+double(i)/1000;
            ties+=float(x+.03)==float(x+.04);
            Axis origin{base/1024,x-1024*(base/1024)};
            auto a=delta({origin.cell,origin.offset+.03},origin);
            auto b=delta({origin.cell,origin.offset+.04},origin);
            CHECK(a && b && float(*a)<float(*b));
        }
    std::cout<<"Pose/frame parity "<<3*set.features.size()<<", 50000 targets, world float ties "<<ties<<", local ties 0\n";
}
