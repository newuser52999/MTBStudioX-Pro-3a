#include "mtb/hm_aml_v10.hpp"
#include <array>
#include <iostream>
#include <stdexcept>
using namespace mtb::hm25;
using namespace mtb::hm25::aml;
void check(bool x){if(!x)throw std::runtime_error("HM AML verification");}
template<int I> double kernel(double x){
 if constexpr(I==1){std::array<double,3> v{1e16,x,-1e16};return mod01::exact_sum(v);}
 if constexpr(I==2)return mod02::sqr(mod02::Interval(x)).hi;
 if constexpr(I==3)return mod03::eval_chebyshev_clenshaw<double>({0,1},x);
 if constexpr(I==4)return mod04::build_poisson_2d_csr(2,2,x).rows;
 if constexpr(I==5)return mod05::integrate_gk15([=](double y){return 2*x*y;},0,1).value;
 if constexpr(I==6)return mod06::dot<double>({x,1.},{1.,0.});
 if constexpr(I==7)return mod07::norm3<double>({x,0.,0.});
 if constexpr(I==8)return mod08::sphere_geodesic_distance<double>({1,0,0},{std::cos(x),std::sin(x),0});
 if constexpr(I==9){mod09::Dual<double> a(x,1);return (a*a).dot;}
 if constexpr(I==10){mod10::FixedPhaseState<double,1> s{{0.},{x}};mod10::step_verlet(s,[](auto const&){return std::array{0.};},1.);return s.q[0];}
 if constexpr(I==11)return mod11::solve_heat_1d_crank_nicolson<double>({0,x,0},1,1,.125,1).u[1];
 if constexpr(I==12)return mod12::wasserstein_1d_exact<double>({0},{1},{x},{1});
 if constexpr(I==13)return mod13::conjugate_gaussian_1d<double>(0,1,1,{x}).mean;
 if constexpr(I==14){mod14::Matrix<double> m(2,2);m(0,0)=x;return mod14::jacobi_svd(m).sigma[0];}
 if constexpr(I==15)return mod15::dwt_haar_inverse<double>(mod15::dwt_haar_forward<double>(std::array<double,2>{x,2*x}))[0];
 if constexpr(I==16)return mod16::radical_inverse(unsigned(8*x),2);
 if constexpr(I==17)return mod17::hilbert_matrix<double,2>()[3]*x;
 if constexpr(I==18)return mod18::adaptive_precision_sum({1e16,x,-1e16}).value.to_double();
 if constexpr(I==19){mod19::XpbdParticle a{},b{};b.x[0]=2*x;double l=0;mod19::xpbd_solve_distance(a,b,x,0,1,l);return b.x[0]-a.x[0];}
 if constexpr(I==20){using E=mod20::ExprNode;static const auto square=[](){auto v=E::var();return E::binary(mod20::OpKind::Mul,v,v);}();return mod20::evaluate(square,x);}
}
template<int I> void test(){
 std::array<double,8> a{},w{}; w.fill(1.);
 using T=Pipeline<Module(I)>;
 auto producer=[](std::size_t i){return kernel<I>((i+1)*.125);};
 for(auto op:{Operation::Sum,Operation::Dot,Operation::Norm2})for(bool rt:{false,true}){
  auto result=T::compute(a,producer,op,rt,op==Operation::Dot?std::span<const double>(w):std::span<const double>{});
  long double ref=0;
  for(int i=0;i<8;i++){
   long double x=(i+1)/8.L;
   long double expected=I==2||I==20?x*x:I==4?4.:I==9?2*x:I==11||I==17?x/3:I==13?x/2:I==16?std::array<double,8>{.5,.25,.75,.125,.625,.375,.875,.0625}[i]:x;
   if(std::abs(a[i]-expected)>1e-12){std::cerr<<I<<" got "<<a[i]<<" expected "<<expected<<'\n';check(false);}
   ref+=op==Operation::Norm2?expected*expected:expected;
  }
  if(op==Operation::Norm2)ref=std::sqrt(ref);
  check(result.usable()&&std::abs(result.value.hi+result.value.lo-ref)<1e-12);
 }
 int calls=0;
 auto both=T::paired(a,[&](std::size_t i){++calls;return producer(i);},Operation::Dot,w);
 check(calls==8);
 for(int j=0;j<2;j++){
   auto v=T::compute(a,producer,Operation::Dot,j==1,w);
   check(both[j].usable()&&v.status==both[j].status&&v.value.hi==both[j].value.hi&&v.value.lo==both[j].value.lo);
 }
 check(!T::paired(a,producer,Operation::Dot,a)[0].usable());
 check(!T::compute(a,producer,Operation::Dot,false,a).usable());
 check(!T::compute(a,producer,Operation::Dot,false).usable());
 check(!T::compute(a,producer,Operation::Sum,false,{},-1).usable());
 std::cout<<"module "<<I<<" passed\n";
}
template<int...Is> void run(std::integer_sequence<int,Is...>){(test<Is+1>(),...);}
int main(){run(std::make_integer_sequence<int,20>());return 0;}
