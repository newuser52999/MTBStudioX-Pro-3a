// MTB AI H2.6. Bounded, offline worker; reuses H2.5 math, graph and admission.
// No file, network, shell, project mutation, model loading, or persistent state.
#include "shared/hm25.hpp"
#include "runtime.hpp"
#include "mtbx/hi/production_graph.hpp"
#include "mtbx/hi/efficiency_policy.hpp"
#include <charconv>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
namespace m=mtbx::h25;
namespace g=m::production;
namespace e=m::efficiency;
namespace {
struct Reader {
    std::istringstream in;
    explicit Reader(const std::string& s):in(s){in.imbue(std::locale::classic());}
    std::string token(){std::string s;if(!(in>>s))throw std::invalid_argument("input");return s;}
    template<class T> T u(){
        static_assert(std::is_unsigned<T>::value,"unsigned only");
        auto s=token();std::uint64_t v=0;
        auto x=std::from_chars(s.data(),s.data()+s.size(),v);
        if(x.ec!=std::errc{}||x.ptr!=s.data()+s.size()||v>std::numeric_limits<T>::max())throw std::invalid_argument("integer");
        return static_cast<T>(v);
    }
    double number(){auto s=token();std::istringstream p(s);p.imbue(std::locale::classic());double v=0;char x=0;
        if(!(p>>v)||(p>>x)||!std::isfinite(v))throw std::invalid_argument("number");
        return v;}
    bool flag(){auto v=u<std::uint8_t>();if(v>1)throw std::invalid_argument("flag");return v!=0;}
    void end(){std::string s;if(in>>s)throw std::invalid_argument("trailing input");}
};
void integer_list(std::ostream& o,const std::vector<std::uint64_t>& xs){
    o<<'[';bool first=true;for(auto x:xs){if(!first)o<<',';first=false;o<<x;}o<<']';
}
void finite(std::ostream& o,double x){
    if(!std::isfinite(x))o<<"null";
    else if(x==0.0&&std::signbit(x))o<<"-0.0";
    else o<<x;
}
void hex(std::ostream& o,const std::vector<std::uint8_t>& v){
    static constexpr char digits[]="0123456789abcdef";o<<'"';for(auto b:v)o<<digits[b>>4U]<<digits[b&15U];o<<'"';
}
g::Rational time(Reader& r){return {r.u<std::uint64_t>(),r.u<std::uint32_t>()};}
g::Graph graph(Reader& r){
    g::Graph v;v.project=r.u<std::uint16_t>();v.schema=r.u<std::uint16_t>();
    v.mode=static_cast<g::Mode>(r.u<std::uint8_t>());v.profile=static_cast<g::Profile>(r.u<std::uint8_t>());
    v.local_players=r.u<std::uint8_t>();v.human_players=r.u<std::uint8_t>();
    v.seed=r.u<std::uint64_t>();v.budget_bytes=r.u<std::uint64_t>();
    auto count=r.u<std::uint32_t>();if(count>g::max_nodes)throw std::invalid_argument("nodes");v.nodes.reserve(count);
    for(std::uint32_t i=0;i<count;++i){
        g::Node n;n.id=r.u<std::uint64_t>();n.identity=r.u<std::uint64_t>();n.seed=r.u<std::uint64_t>();
        n.revision=r.u<std::uint32_t>();n.generator=static_cast<g::Generator>(r.u<std::uint8_t>());
        n.origin=static_cast<g::Origin>(r.u<std::uint8_t>());n.locked=r.flag();n.reserved_bytes=r.u<std::uint64_t>();
        n.scale_milli=r.u<std::uint32_t>();n.start=time(r);n.duration=time(r);
        auto receipt=r.token();if(receipt.size()!=64)throw std::invalid_argument("receipt");
        for(std::size_t j=0;j<32;++j){unsigned x=0;const auto* p=receipt.data()+2*j;auto c=std::from_chars(p,p+2,x,16);
            if(c.ec!=std::errc{}||c.ptr!=p+2||x>255)throw std::invalid_argument("receipt");
            n.receipt[j]=static_cast<std::uint8_t>(x);}
        auto deps=r.u<std::uint32_t>();if(deps>g::max_dependencies)throw std::invalid_argument("dependencies");
        for(std::uint32_t j=0;j<deps;++j)n.dependencies.push_back(r.u<std::uint64_t>());
        v.nodes.push_back(std::move(n));
    }
    return v;
}
void graph_result(std::ostream& o,const g::Graph& v,const g::Diff* d=nullptr){
    auto s=g::schedule(v);std::vector<std::uint8_t> bytes;
    if(s.validation.ok())s.validation=g::serialize(v,bytes);
    o<<"{\"ok\":"<<(s.validation.ok()?"true":"false")<<",\"error\":"<<static_cast<unsigned>(s.validation.error)
     <<",\"node\":"<<s.validation.node<<",\"order\":";integer_list(o,s.order);
    o<<",\"canonical_ir_hex\":";hex(o,bytes);
    if(d){o<<",\"changed\":";integer_list(o,d->changed);o<<",\"invalidated\":";integer_list(o,d->invalidated);}
    o<<'}';
}
void dispatch(Reader& r,std::ostream& o){
    auto cmd=r.token();
    if(cmd=="aml"){
        const auto id=r.u<unsigned>(), n=r.u<unsigned>();
        if(!id||id>20||!n||n>256)throw std::invalid_argument("aml");
        mtb::math10::Values args(n);
        for(auto& x:args){
            const auto token=r.token();
            auto parsed=std::from_chars(token.data(),token.data()+token.size(),x);
            if(parsed.ec!=std::errc{}||parsed.ptr!=token.data()+token.size()||
               !std::isfinite(x)||std::fpclassify(x)==FP_SUBNORMAL)
                throw std::invalid_argument("binary64 input");
        }
        r.end();
        auto result=mtb::math10::run(id,args);
        if(!result.ok)throw std::invalid_argument("module");
        o<<"{\"ok\":true,\"values\":[";
        bool first=true;
        for(double x:result.values){if(!first)o<<',';first=false;finite(o,x);}
        o<<"]}";
    }else if(cmd=="math"){
        auto op=r.u<std::uint8_t>(),tier=r.u<std::uint8_t>();
        if(op>static_cast<unsigned>(m::Operation::Multiply)||tier>static_cast<unsigned>(m::Tier::ExactDD))throw std::invalid_argument("enum");
        auto rt=r.flag(),offline=r.flag();auto tol=r.number();auto count=r.u<std::uint32_t>();
        // MCP support deliberately bounded below offline batch cap.
        if(count>4096||tol<=0||tol>1)throw std::invalid_argument("math limit");
        std::vector<double> a(count),b;for(auto& x:a)x=r.number();
        auto operation=static_cast<m::Operation>(op);if(m::uses_b(operation)){b.resize(count);for(auto& x:b)x=r.number();}
        r.end();auto v=mtb::hm25::checked({operation,a.data(),b.data(),count},{static_cast<m::Tier>(tier),rt,offline,tol});
        o<<"{\"ok\":"<<(v.usable()?"true":"false")<<",\"status\":"<<static_cast<unsigned>(v.status)<<",\"tier\":"<<static_cast<unsigned>(v.used)
         <<",\"hi\":";finite(o,v.value.hi);o<<",\"lo\":";finite(o,v.value.lo);o<<",\"relative_estimate\":";finite(o,v.relative_estimate);
        o<<",\"escalated\":"<<(v.escalated?"true":"false")<<'}';
    }else if(cmd=="memory"){
        e::MemoryRequest q;q.weights=r.u<std::uint64_t>();q.kv_cache=r.u<std::uint64_t>();q.workspace=r.u<std::uint64_t>();
        q.sidecar_host=r.u<std::uint64_t>();q.other_uma=r.u<std::uint64_t>();q.active_weight_banks=r.u<std::uint8_t>();
        q.advanced_approved=r.flag();q.available_uma=r.u<std::uint64_t>();r.end();auto v=e::admit(q);
        o<<"{\"ok\":"<<(v.status==e::MemoryStatus::Admitted?"true":"false")<<",\"status\":"<<static_cast<unsigned>(v.status)
         <<",\"total_bytes\":"<<v.total<<",\"limit_bytes\":"<<v.limit<<'}';
    }else if(cmd=="graph"){
        auto v=graph(r);r.end();graph_result(o,v);
    }else if(cmd=="reedit"){
        auto v=graph(r);auto count=r.u<std::uint32_t>();if(count>g::max_nodes)throw std::invalid_argument("edits");
        std::vector<g::NodeEdit> edits;edits.reserve(count);
        for(std::uint32_t i=0;i<count;++i){
            g::NodeEdit x;x.id=r.u<std::uint64_t>();x.expected_revision=r.u<std::uint32_t>();
            if(r.flag())x.scale_milli=r.u<std::uint32_t>();
            if(r.flag())x.seed=r.u<std::uint64_t>();
            if(r.flag())x.start=time(r);
            if(r.flag())x.duration=time(r);
            edits.push_back(x);
        }
        r.end();g::Graph proposed;auto d=g::stage_reedit(v,edits,proposed);
        if(!d.validation.ok()){o<<"{\"ok\":false,\"error\":"<<static_cast<unsigned>(d.validation.error)<<",\"node\":"<<d.validation.node<<'}';return;}
        graph_result(o,proposed,&d);
    }else throw std::invalid_argument("command");
}
}
int main(){
    std::cin.imbue(std::locale::classic());std::cout.imbue(std::locale::classic());
    // Bound even direct worker calls, not just MCP input.
    std::string s;char c=0;
    while(std::cin.get(c)){if(c=='\n')break;if(s.size()>=1048576U){std::cout<<"{\"ok\":false,\"error\":\"input_limit\"}\n";return 2;}s+=c;}
    try{if(std::cin.peek()!=std::char_traits<char>::eof())throw std::invalid_argument("extra request");
        Reader r(s);std::ostringstream out;out.imbue(std::locale::classic());out<<std::setprecision(17);dispatch(r,out);std::cout<<out.str()<<'\n';return 0;
    }catch(const std::exception&){std::cout<<"{\"ok\":false,\"error\":\"invalid_request\"}\n";return 2;}
}
