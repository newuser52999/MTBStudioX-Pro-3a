#include "mtbx/hi/production_graph.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <numeric>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace mtbx::h25::production {
namespace {
Validation fail(Error e,std::uint64_t n=0){return {e,n};}
template<class E> bool within(E e,E max){return static_cast<unsigned>(e)<=static_cast<unsigned>(max);}
bool rational_ok(const Rational& t){
    return t.den>0&&t.den<=1000000U&&t.num<=1000000000000ULL&&std::gcd(t.num,static_cast<std::uint64_t>(t.den))==1;
}
bool same_time(const Rational& a,const Rational& b){return a.num==b.num&&a.den==b.den;}
std::vector<std::uint64_t> sorted_deps(const Node& n){auto d=n.dependencies;std::sort(d.begin(),d.end());return d;}
bool same_payload(const Node& a,const Node& b){
    return a.id==b.id&&a.identity==b.identity&&a.seed==b.seed&&a.generator==b.generator&&
           a.origin==b.origin&&a.locked==b.locked&&a.reserved_bytes==b.reserved_bytes&&
           a.scale_milli==b.scale_milli&&same_time(a.start,b.start)&&same_time(a.duration,b.duration)&&
           sorted_deps(a)==sorted_deps(b)&&std::equal(std::begin(a.receipt),std::end(a.receipt),std::begin(b.receipt));
}
bool same_node(const Node& a,const Node& b){return a.revision==b.revision&&same_payload(a,b);}
using Index=std::unordered_map<std::uint64_t,std::size_t>;
Validation index_graph(const Graph& g,Index& byid){
    if(g.project!=project_version||g.schema!=schema_version)return fail(Error::Version);
    if(!within(g.mode,Mode::Hybrid)||!within(g.profile,Profile::Fps))return fail(Error::InvalidEnum);
    if(g.local_players>4||g.human_players>9||g.local_players>g.human_players||
       (g.profile==Profile::SurvivalHorror&&g.human_players>2)||
       (g.profile==Profile::None&&(g.human_players||g.local_players)))return fail(Error::PlayerLimit);
    if(g.nodes.size()>max_nodes)return fail(Error::Limit);
    if(g.budget_bytes==0||g.budget_bytes>max_uma_bytes)return fail(Error::Budget);
    byid.reserve(g.nodes.size());
    std::uint64_t total=0;
    for(std::size_t i=0;i<g.nodes.size();++i){
        const auto& n=g.nodes[i];
        if(n.id==0||n.identity==0)return fail(Error::BadId,n.id);
        if(!byid.emplace(n.id,i).second)return fail(Error::DuplicateId,n.id);
        if(!within(n.generator,Generator::Music)||!within(n.origin,Origin::Manual))
            return fail(Error::InvalidEnum,n.id);
        if(n.revision==0||n.scale_milli==0||n.scale_milli>1000000U)
            return fail(Error::BadParameter,n.id);
        if(g.mode==Mode::Native&&n.origin!=Origin::Native&&n.origin!=Origin::Manual)
            return fail(Error::BadOrigin,n.id);
        if(!rational_ok(n.start)||!rational_ok(n.duration)||
           (n.duration.num==0&&n.start.num!=0))
            return fail(Error::BadTimeline,n.id);
        if(n.dependencies.size()>max_dependencies)return fail(Error::Limit,n.id);
        if(n.reserved_bytes>g.budget_bytes-total)return fail(Error::Budget,n.id);
        total+=n.reserved_bytes; // conservative aggregate reservation, not measured peak RAM
        auto deps=sorted_deps(n);
        if(std::adjacent_find(deps.begin(),deps.end())!=deps.end())return fail(Error::DuplicateDependency,n.id);
    }
    for(const auto& n:g.nodes)for(auto d:n.dependencies){
        if(d==n.id)return fail(Error::Cycle,n.id);
        if(byid.find(d)==byid.end())return fail(Error::MissingDependency,n.id);
    }
    return {};
}
constexpr std::array<std::uint8_t,8> magic{{'M','T','B','P','G','I','R',1}};
struct Writer{
    std::vector<std::uint8_t> data;
    void u8(std::uint8_t v){data.push_back(v);}
    void uint(std::uint64_t v,unsigned bytes){
        for(unsigned i=0;i<bytes;++i){u8(static_cast<std::uint8_t>(v&255U));v>>=8U;}
    }
    void time(const Rational& t){uint(t.num,8);uint(t.den,4);}
};
struct Reader{
    const std::vector<std::uint8_t>& data;
    std::size_t pos=0;bool ok=true;
    std::uint64_t uint(unsigned bytes){
        if(bytes>data.size()-pos){ok=false;return 0;}
        std::uint64_t v=0;for(unsigned i=0;i<bytes;++i)v|=static_cast<std::uint64_t>(data[pos++])<<(8U*i);
        return v;
    }
    std::uint8_t u8(){return static_cast<std::uint8_t>(uint(1));}
    Rational time(){auto n=uint(8);auto d=static_cast<std::uint32_t>(uint(4));return {n,d};}
};
}
std::uint64_t derive_seed(std::uint64_t root,std::uint64_t id) noexcept{
    // Stable unsigned SplitMix64 finalizer, for deterministic seed derivation.
    std::uint64_t x=root+id*0x9e3779b97f4a7c15ULL;
    x=(x^(x>>30U))*0xbf58476d1ce4e5b9ULL;
    x=(x^(x>>27U))*0x94d049bb133111ebULL;return x^(x>>31U);
}
Schedule schedule(const Graph& g){
    Schedule out;Index idx;out.validation=index_graph(g,idx);
    if(!out.validation.ok())return out;
    std::vector<std::size_t> pending(g.nodes.size());
    std::vector<std::vector<std::size_t>> children(g.nodes.size());
    using Q=std::pair<std::uint64_t,std::size_t>;
    std::priority_queue<Q,std::vector<Q>,std::greater<Q>> ready;
    for(std::size_t i=0;i<g.nodes.size();++i){
        pending[i]=g.nodes[i].dependencies.size();
        if(!pending[i])ready.emplace(g.nodes[i].id,i);
        for(auto d:g.nodes[i].dependencies)children[idx.at(d)].push_back(i);
    }
    while(!ready.empty()){
        auto a=ready.top();ready.pop();out.order.push_back(a.first);
        for(auto c:children[a.second])if(--pending[c]==0)ready.emplace(g.nodes[c].id,c);
    }
    if(out.order.size()!=g.nodes.size()){out.order.clear();out.validation=fail(Error::Cycle);}
    return out;
}
Validation validate(const Graph& g){return schedule(g).validation;}
Validation serialize(const Graph& g,std::vector<std::uint8_t>& dest){
    auto valid=validate(g);if(!valid.ok())return valid;
    Writer w;
    w.data.insert(w.data.end(),magic.begin(),magic.end());
    w.uint(g.project,2);w.uint(g.schema,2);w.u8(static_cast<std::uint8_t>(g.mode));
    w.u8(static_cast<std::uint8_t>(g.profile));w.u8(g.local_players);w.u8(g.human_players);
    w.uint(g.seed,8);w.uint(g.budget_bytes,8);w.uint(g.nodes.size(),4);
    std::vector<const Node*> sorted;
    for(const auto& n:g.nodes)sorted.push_back(&n);
    std::sort(sorted.begin(),sorted.end(),[](const Node* a,const Node* b){return a->id<b->id;});
    for(const Node* n:sorted){
        w.uint(n->id,8);w.uint(n->identity,8);w.uint(n->seed,8);w.uint(n->revision,4);
        w.u8(static_cast<std::uint8_t>(n->generator));w.u8(static_cast<std::uint8_t>(n->origin));
        w.u8(n->locked?1U:0U);w.uint(n->reserved_bytes,8);w.uint(n->scale_milli,4);
        w.time(n->start);w.time(n->duration);
        for(auto b:n->receipt)w.u8(b);
        auto deps=sorted_deps(*n);
        w.uint(deps.size(),2);for(auto d:deps)w.uint(d,8);
    }
    if(w.data.size()>max_serialized_bytes)return fail(Error::Limit);
    dest=std::move(w.data);return {};
}
Validation deserialize(const std::vector<std::uint8_t>& bytes,Graph& dest){
    if(bytes.size()>max_serialized_bytes)return fail(Error::Limit);
    Reader r{bytes};for(auto b:magic)if(r.u8()!=b||!r.ok)return fail(Error::Malformed);
    Graph g;g.project=static_cast<std::uint16_t>(r.uint(2));g.schema=static_cast<std::uint16_t>(r.uint(2));
    if(!r.ok)return fail(Error::Malformed);
    if(g.project!=project_version||g.schema!=schema_version)return fail(Error::Version);
    g.mode=static_cast<Mode>(r.u8());g.profile=static_cast<Profile>(r.u8());
    g.local_players=r.u8();g.human_players=r.u8();g.seed=r.uint(8);g.budget_bytes=r.uint(8);
    auto count=r.uint(4);if(!r.ok)return fail(Error::Malformed);if(count>max_nodes)return fail(Error::Limit);
    g.nodes.reserve(static_cast<std::size_t>(count));
    for(std::uint64_t i=0;i<count;++i){
        Node n;n.id=r.uint(8);n.identity=r.uint(8);n.seed=r.uint(8);
        n.revision=static_cast<std::uint32_t>(r.uint(4));n.generator=static_cast<Generator>(r.u8());
        n.origin=static_cast<Origin>(r.u8());auto locked=r.u8();
        if(locked>1)return fail(Error::Malformed,n.id);
        n.locked=locked!=0;n.reserved_bytes=r.uint(8);n.scale_milli=static_cast<std::uint32_t>(r.uint(4));
        n.start=r.time();n.duration=r.time();for(auto& b:n.receipt)b=r.u8();
        auto d=r.uint(2);if(!r.ok)return fail(Error::Malformed,n.id);
        if(d>max_dependencies)return fail(Error::Limit,n.id);
        n.dependencies.reserve(static_cast<std::size_t>(d));
        for(std::uint64_t j=0;j<d;++j)n.dependencies.push_back(r.uint(8));
        if(!r.ok)return fail(Error::Malformed,n.id);
        g.nodes.push_back(std::move(n));
    }
    if(!r.ok||r.pos!=bytes.size())return fail(Error::Malformed);
    std::vector<std::uint8_t> canonical;auto v=serialize(g,canonical);if(!v.ok())return v;
    if(canonical!=bytes)return fail(Error::NonCanonical);
    dest=std::move(g);return {};
}
Diff plan_reedit(const Graph& cur,const Graph& next){
    Diff d;d.validation=validate(cur);if(!d.validation.ok())return d;
    auto scheduled=schedule(next);d.validation=scheduled.validation;if(!d.validation.ok())return d;
    Index c,n;for(std::size_t i=0;i<cur.nodes.size();++i)c.emplace(cur.nodes[i].id,i);
    for(std::size_t i=0;i<next.nodes.size();++i)n.emplace(next.nodes[i].id,i);
    const bool global=cur.mode!=next.mode||cur.profile!=next.profile||cur.seed!=next.seed||
        cur.local_players!=next.local_players||cur.human_players!=next.human_players;
    d.graph_metadata_changed=global||cur.budget_bytes!=next.budget_bytes;
    std::unordered_set<std::uint64_t> affected;
    for(const auto& a:cur.nodes){
        auto it=n.find(a.id);
        if(it==n.end()){
            if(a.locked){d.validation=fail(Error::LockConflict,a.id);return d;}
            d.removed.push_back(a.id);continue;
        }
        const auto& b=next.nodes[it->second];
        // Identity cannot silently drift; a new identity requires a new node.
        if(a.identity!=b.identity){d.validation=fail(Error::RevisionConflict,a.id);return d;}
        if(!same_node(a,b)){
            if(a.locked){d.validation=fail(Error::LockConflict,a.id);return d;}
            if(b.revision<=a.revision){d.validation=fail(Error::RevisionConflict,a.id);return d;}
            d.changed.push_back(a.id);affected.insert(a.id);
        }
    }
    for(const auto& b:next.nodes)if(c.find(b.id)==c.end()){d.added.push_back(b.id);affected.insert(b.id);}
    // Topological order propagates invalidation transitively, without mutating
    // either graph. Locked downstream nodes cannot be silently regenerated.
    for(auto id:scheduled.order){
        const auto& b=next.nodes[n.at(id)];
        bool hit=global||affected.find(id)!=affected.end();
        for(auto dep:b.dependencies)hit=hit||affected.find(dep)!=affected.end();
        if(hit){
            auto old=c.find(id);
            if(old!=c.end()&&cur.nodes[old->second].locked){d.validation=fail(Error::LockConflict,id);return d;}
            affected.insert(id);d.invalidated.push_back(id);
        }
    }
    std::sort(d.added.begin(),d.added.end());std::sort(d.removed.begin(),d.removed.end());
    std::sort(d.changed.begin(),d.changed.end());return d;
}
Diff stage_reedit(const Graph& current,const std::vector<NodeEdit>& edits,Graph& proposed){
    auto v=validate(current);if(!v.ok()){Diff d;d.validation=v;return d;}
    auto reject=[](Error e,std::uint64_t id=0){Diff d;d.validation=fail(e,id);return d;};
    if(edits.size()>max_nodes)return reject(Error::Limit);
    Graph trial=current;Index idx;
    for(std::size_t i=0;i<trial.nodes.size();++i)idx.emplace(trial.nodes[i].id,i);
    std::unordered_set<std::uint64_t> seen;
    for(const auto& e:edits){
        if(!seen.insert(e.id).second)return reject(Error::DuplicateId,e.id);
        auto it=idx.find(e.id);if(it==idx.end())return reject(Error::BadId,e.id);
        auto& n=trial.nodes[it->second];
        if(n.locked)return reject(Error::LockConflict,e.id);
        if(n.revision!=e.expected_revision||n.revision==std::numeric_limits<std::uint32_t>::max())
            return reject(Error::RevisionConflict,e.id);
        if(!e.scale_milli&&!e.seed&&!e.start&&!e.duration)return reject(Error::BadParameter,e.id);
        Node old=n;
        if(e.scale_milli)n.scale_milli=*e.scale_milli;
        if(e.seed)n.seed=*e.seed;
        if(e.start)n.start=*e.start;
        if(e.duration)n.duration=*e.duration;
        if(!same_payload(old,n))++n.revision;
    }
    auto d=plan_reedit(current,trial);
    if(d.validation.ok())proposed=std::move(trial);
    return d;
}

}
