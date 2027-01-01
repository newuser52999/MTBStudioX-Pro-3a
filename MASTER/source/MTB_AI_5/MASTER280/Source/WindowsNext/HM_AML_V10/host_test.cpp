#include "../Source/Core/hybrid_engine.hpp"
#include <iostream>
#include <stdexcept>
#include <sstream>
#include <set>
int main(){
  using namespace mtb;
  hybrid::HybridEngine host;
  using V = math10::Values;
  const V args[] = {{1e16, 3.5, -1e16},
                    {-2, 1},
                    {0, 1, 2, 3},
                    {1, 1, 1, 1},
                    {0, 1},
                    {2, 4},
                    {.5, 1, 0, 0, 0, 0, 0, 0, 1},
                    {1, 0, 0, 0, 1, 0},
                    {0},
                    {1, 0, .1},
                    {0, 0, 1, 0},
                    {0, 1, 1, 2},
                    {0, 4, 1, 2.5, 2.5, 2.5, 2.5},
                    {3, 0, 0, 2},
                    {1, 0, 0, 0},
                    {.5},
                    {1, 0, 0, 1},
                    {2, 1, 2, 3},
                    {2, 3, 1, 0, 0, 1},
                    {.4}};
  const double expected[] = {3.5,
                             0,
                             -2,
                             1.0 / 18.0, // h=1/3, each row sums to 2/h^2
                             .746824132812427,
                             3,
                             std::sqrt(.5),
                             std::acos(-1.) / 2,
                             0,
                             .995,
                             0,
                             1,
                             40. / 17,
                             3,
                             1,
                             0,
                             1,
                             17,
                             0,
                             1};

  std::set<std::string> ids;
  for(const auto& item:math10::lessons())
   if(!ids.emplace(item.id).second)throw std::runtime_error("duplicate lesson");
  for (unsigned i=1;i<=20;i++){
   auto r=host.native_math(i,args[i-1]);
   if(!r.ok || r.values.empty() || std::abs(r.values[0]-expected[i-1])>1e-8){
    std::cerr<<i<<" "<<r.error<<"\n";return 2;
   }
   bool covered=false;
   for(const auto& l:math10::lessons())covered|=l.module==i;
   if(!covered)throw std::runtime_error("missing lesson");
   std::ostringstream s;s<<"/math "<<i;
   for(auto v:args[i-1])s<<" "<<v;
   if(math10::command(s.str()).find("HM AML V10 / ")!=0)throw std::runtime_error("command");
   auto norm=hm25::aml::reduce(r);
   double ref=0;for(double x:r.values)ref=std::hypot(ref,x);
   if(!norm.usable()||std::abs(norm.value.hi+norm.value.lo-ref)>1e-12*(1+ref))
    throw std::runtime_error("HM norm");
  }
  if(host.native_math(0,{1}).ok||host.native_math(21,{1}).ok||
     hm25::aml::reduce(host.native_math(3,{})).usable())return 3;
  std::cout<<"20 host calls, commands and HM norms passed, lessons "<<ids.size()<<"\n";
}
