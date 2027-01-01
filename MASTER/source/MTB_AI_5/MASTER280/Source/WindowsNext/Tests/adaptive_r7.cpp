#include "game_ai_live.hpp"
#include "mtb/hm_aml_v10.hpp"
#include <array>
#include <limits>
#include <stdexcept>
using namespace mtb::hm25;
static void verify(bool ok){if(!ok)throw std::runtime_error("adaptive precision regression");}
int main(){
 using Pipe=aml::Pipeline<aml::Module::adaptive_precision>;
 std::array<double,3> out{},in{1,2,3};
 unsigned produced=0;
 auto source=[&](std::size_t j){++produced; return in[j];};
 auto pair=Pipe::paired(out,source);
 verify(produced==3 && pair[0].used==Tier::Guarded && pair[1].used==Tier::FastRT);
 verify(pair[0].value.hi==6 && pair[1].value.hi==6);
 in={1,0x1p-80,0};
 auto tight=Pipe::compute(out,source,Operation::Sum,false,{},1e-28);
 verify(tight.escalated&&tight.usable()&&tight.value.hi==1&&tight.value.lo==0x1p-80);
 in={1e16,1,-1e16};
 auto cancel=Pipe::compute(out,source);
 verify(cancel.used==Tier::ExactDD&&cancel.value.hi==1);
 in[2]=std::numeric_limits<double>::infinity();
 for(double tol:{1e-13,1e-28})
   verify(Pipe::compute(out,source,Operation::Sum,false,{},tol).status==Status::NonFinite);
 for(int sign:{-1,1}){
    double base=sign*0x1p60;
    mtb::hybrid::AgentState t{base,0};
    t.rx=sign;
    verify(mtb::hybrid::advance_agent(mtb::sim_make::EngineId::Platformer,t,{base,0},.01));
    verify(t.x==base&&t.rx==0);
 }
}
