#include "mtb_h30_math.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
namespace a=mtb::ai::creative::h30;
static void need(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(){
 a::Counters c{};
 {
  a::Scope scope(c);
  const std::array<double,3> input{1e16,1.,-1e16};
  need(a::sum(input)==1.,"H2 exact cancellation");
  auto n=a::normal3({1e308,1e308,0.});
  need(std::abs(n[0]-std::sqrt(.5))<2e-15&&std::abs(n[1]-n[0])<2e-15&&n[2]==0.,"scaled normal overflow");
  auto z=a::normal3({0,0,0});need(z==std::array<double,3>{0,1,0},"zero fallback");
  const double b=-1e12,v=2e8;
  const double old=-b-std::sqrt(b*b-v),now=a::ray_hit(b,v);
  need(std::abs(now-1e-4)<1e-17&&std::abs(now-1e-4)<std::abs(old-1e-4),"stable ray near root");
  double x=-100000001.,y=x*x;
  need(a::ray_hit(x,y)==100000000.,"exact near tangent");
  need(std::isinf(a::ray_hit(-1.,2.)),"ray miss");
  need(c.guarded>=1&&c.exact>=2&&c.rejected==0,"guarded/exact actual calls");
  std::cout<<"stable_ray_old="<<old<<" stable_ray_new="<<now<<" guarded="<<c.guarded<<" exact="<<c.exact<<"\n";
 }
 need(a::active==nullptr,"scope restored");
 auto prior=c.exact;
 (void)a::sum(std::array<double,3>{1e16,1.,-1e16});
 need(c.exact==prior,"no offline escalation outside scope");
 std::cout<<"PASS H3.0 robust normals, guarded sums, ray cancellation, scope isolation\n";
}
