#include "mtbx/hi/production_graph.hpp"
#include <algorithm>
#include <iostream>
#include <random>
#include <unordered_map>
using namespace mtbx::h25::production;
Graph fixture(Mode mode=Mode::Native,Profile profile=Profile::Racing){
    Graph g;g.mode=mode;g.profile=profile;g.seed=234;g.human_players=profile==Profile::None?0:2;g.local_players=g.human_players;
    for(std::uint64_t i=1;i<=8;++i){
        Node n;n.id=i;n.identity=100+i;n.seed=derive_seed(g.seed,i);n.generator=static_cast<Generator>(i-1);
        n.origin=mode==Mode::Native?Origin::Native:mode==Mode::AI?Origin::ModelProposal:Origin::HybridProposal;
        n.reserved_bytes=1024;if(i>1)n.dependencies.push_back(i-1);
        if(i>=6){n.start={i-6,1};n.duration={1,24};}g.nodes.push_back(n);
    }return g;
}
int main(){
    int checks=0,fail=0;auto ck=[&](bool ok,const char* name){++checks;if(!ok){++fail;if(fail<25)std::cerr<<"FAIL "<<name<<'\n';}};
    std::vector<std::uint8_t> bytes;
    for(auto mode:{Mode::Native,Mode::AI,Mode::Hybrid})for(auto profile:{Profile::None,Profile::Racing,Profile::SurvivalHorror,Profile::Platformer,Profile::Fighting,Profile::SimMake,Profile::Fps}){
        auto g=fixture(mode,profile);ck(validate(g).ok(),"mode profile validate");
        ck(serialize(g,bytes).ok(),"serialize");
        Graph read;ck(deserialize(bytes,read).ok(),"deserialize");
        std::vector<std::uint8_t> again;ck(serialize(read,again).ok()&&again==bytes,"canonical roundtrip");
        std::reverse(g.nodes.begin(),g.nodes.end());ck(serialize(g,again).ok()&&again==bytes,"order independent");
        auto order=schedule(g);ck(order.validation.ok()&&order.order==std::vector<std::uint64_t>({1,2,3,4,5,6,7,8}),"dependency order");
        ck(plan_reedit(g,read).invalidated.empty(),"unchanged diff");
    }
    auto g=fixture();auto h=g;h.nodes[4].scale_milli=1200;h.nodes[4].revision++;
    auto diff=plan_reedit(g,h);
    ck(diff.validation.ok()&&diff.changed==std::vector<std::uint64_t>({5})&&diff.invalidated==std::vector<std::uint64_t>({5,6,7,8}),"minimal downstream");
    h.nodes[4].revision--;ck(plan_reedit(g,h).validation.error==Error::RevisionConflict,"stale revision");
    h=g;h.nodes[4].identity++;h.nodes[4].revision++;ck(plan_reedit(g,h).validation.error==Error::RevisionConflict,"identity drift");
    g.nodes[7].locked=true;h=g;h.nodes[4].revision++;h.nodes[4].scale_milli=2000;
    ck(plan_reedit(g,h).validation.error==Error::LockConflict,"locked dependent");
    h=g;h.nodes.pop_back();ck(plan_reedit(g,h).validation.error==Error::LockConflict,"locked removal");
    h=g;h.seed++;ck(plan_reedit(g,h).validation.error==Error::LockConflict,"global reseed locked");
    g=fixture();h=g;h.nodes.pop_back();ck(plan_reedit(g,h).removed==std::vector<std::uint64_t>({8}),"remove unlocked leaf");
    h=g;h.nodes[0].dependencies={8};ck(validate(h).error==Error::Cycle,"cycle");
    h=g;h.nodes[0].dependencies={1};ck(validate(h).error==Error::Cycle,"self cycle");
    h=g;h.nodes[1].dependencies={1,1};ck(validate(h).error==Error::DuplicateDependency,"dupe dep");
    h=g;h.nodes[1].dependencies={99};ck(validate(h).error==Error::MissingDependency,"dangling");
    h=g;h.nodes[0].id=2;ck(validate(h).error==Error::DuplicateId,"dupe id");
    h=g;h.nodes[0].id=0;ck(validate(h).error==Error::BadId,"zero id");
    h=g;h.project=8;ck(validate(h).error==Error::Version,"reject V8");
    h=g;h.schema=2;ck(validate(h).error==Error::Version,"unknown schema");
    h=g;h.local_players=5;h.human_players=5;ck(validate(h).error==Error::PlayerLimit,"local cap");
    h=g;h.profile=Profile::SurvivalHorror;h.human_players=3;ck(validate(h).error==Error::PlayerLimit,"horror cap");
    h=g;h.human_players=10;ck(validate(h).error==Error::PlayerLimit,"slot cap");
    h=g;h.budget_bytes=2000;ck(validate(h).error==Error::Budget,"aggregate admission");
    h=g;h.nodes[0].reserved_bytes=~std::uint64_t{0};ck(validate(h).error==Error::Budget,"overflow budget");
    h=g;h.nodes[2].origin=Origin::ModelProposal;ck(validate(h).error==Error::BadOrigin,"native provenance");
    h=g;h.nodes[2].duration={2,4};ck(validate(h).error==Error::BadTimeline,"noncanonical rational");
    h=g;h.nodes[2].duration={1,0};ck(validate(h).error==Error::BadTimeline,"zero denominator");
    h=g;h.nodes[2].start={1,1};ck(validate(h).error==Error::BadTimeline,"untimed start");
    h=g;h.nodes[2].generator=static_cast<Generator>(255);ck(validate(h).error==Error::InvalidEnum,"unknown generator");
    h=g;h.nodes[2].scale_milli=0;ck(validate(h).error==Error::BadParameter,"invalid scale");
    h=g;h.nodes.resize(max_nodes+1);ck(validate(h).error==Error::Limit,"node cap");
    h=g;h.nodes[0].dependencies.resize(max_dependencies+1);ck(validate(h).error==Error::Limit,"edge cap");
    g=fixture();Graph staged;NodeEdit e;e.id=5;e.expected_revision=1;e.scale_milli=1500;
    auto staged_diff=stage_reedit(g,{e},staged);
    ck(staged_diff.validation.ok()&&staged.nodes[4].scale_milli==1500&&staged.nodes[4].revision==2&&g.nodes[4].scale_milli==1000,"typed atomic patch");
    ck(staged_diff.changed==std::vector<std::uint64_t>({5})&&staged_diff.invalidated==std::vector<std::uint64_t>({5,6,7,8}),"patch minimal");
    std::vector<std::uint8_t> stage_before,stage_after;ck(serialize(staged,stage_before).ok(),"stage receipt");
    NodeEdit stale=e;stale.expected_revision=2;
    ck(stage_reedit(g,{stale},staged).validation.error==Error::RevisionConflict,"stale patch");
    ck(stage_reedit(g,{e,e},staged).validation.error==Error::DuplicateId,"duplicate patch op");
    NodeEdit invalid=e;invalid.scale_milli=0;
    ck(stage_reedit(g,{invalid},staged).validation.error==Error::BadParameter,"invalid typed patch");
    ck(serialize(staged,stage_after).ok()&&stage_before==stage_after,"failed patch atomic");
    auto locked=g;locked.nodes[7].locked=true;
    ck(stage_reedit(locked,{e},staged).validation.error==Error::LockConflict,"downstream lock patch");
    NodeEdit no_op=e;no_op.scale_milli=1000;
    ck(stage_reedit(g,{no_op},staged).validation.ok()&&staged.nodes[4].revision==1,"no-op revision stable");
    ck(serialize(g,bytes).ok(),"base encode");
    Graph dest=fixture(Mode::Hybrid);std::vector<std::uint8_t> before,after;ck(serialize(dest,before).ok(),"dest");
    for(std::size_t n=0;n<bytes.size();++n){
        std::vector<std::uint8_t> truncated(bytes.begin(),bytes.begin()+static_cast<std::ptrdiff_t>(n));
        ck(!deserialize(truncated,dest).ok(),"truncation rejection");
        ck(serialize(dest,after).ok()&&before==after,"failed decode atomic");
    }
    auto extra=bytes;extra.push_back(0);ck(!deserialize(extra,dest).ok(),"trailing data");
    extra=bytes;extra[0]=0;ck(!deserialize(extra,dest).ok(),"bad magic");
    std::mt19937_64 rng(20261228);
    for(unsigned k=0;k<500;++k){
        Graph f;f.seed=rng();f.mode=static_cast<Mode>(k%3);
        const std::size_t size=1U+static_cast<std::size_t>(rng()%40U);
        for(std::size_t i=0;i<size;++i){
            Node n;n.id=i+1;n.identity=n.id;n.seed=derive_seed(f.seed,n.id);
            n.generator=static_cast<Generator>(rng()%8U);n.reserved_bytes=128;
            if(i>0)n.dependencies.push_back(1U+rng()%i);
            if(i>2){auto dep=1U+rng()%i;if(dep!=n.dependencies[0])n.dependencies.push_back(dep);}
            f.nodes.push_back(n);
        }
        auto sc=schedule(f);bool valid=sc.validation.ok()&&sc.order.size()==size;
        std::unordered_map<std::uint64_t,std::size_t> indices;
        for(std::size_t i=0;i<sc.order.size();++i)indices[sc.order[i]]=i;
        for(const auto& n:f.nodes)for(auto dep:n.dependencies)valid=valid&&indices.at(dep)<indices.at(n.id);
        ck(valid,"random DAG");
        ck(serialize(f,bytes).ok(),"random encode");
        std::shuffle(f.nodes.begin(),f.nodes.end(),rng);
        ck(serialize(f,after).ok()&&after==bytes,"random canonical");
        ck(deserialize(bytes,dest).ok(),"random roundtrip");
        ck(serialize(dest,after).ok()&&after==bytes,"random roundtrip bytes");
        // Mutate one byte; accepted data must itself be canonical and valid.
        auto mut=bytes;mut[static_cast<std::size_t>(rng()%mut.size())]^=static_cast<std::uint8_t>(1U<<(rng()%8U));
        auto decoded=deserialize(mut,dest);
        if(decoded.ok())ck(serialize(dest,after).ok()&&after==mut&&validate(dest).ok(),"mutation accepted canonical");
        else ck(!decoded.ok(),"mutation rejected");
    }
    std::cout<<"Production Graph "<<checks-fail<<"/"<<checks<<" checks passed\n";return fail?1:0;
}
