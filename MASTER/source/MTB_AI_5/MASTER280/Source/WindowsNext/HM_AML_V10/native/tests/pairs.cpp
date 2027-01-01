#include "mtb/mod12_optimal_transport.hpp"
#include "mtb/mod14_tensor_decomposition.hpp"
#include "runtime.hpp"
#include <stdexcept>
#include <limits>
#include <cmath>
#include <iostream>
using namespace mtb::math;
void require(bool x){if(!x)throw std::runtime_error("AML pair precision");}
int main(){
  auto s=mtb::math10::run(14,{1e100,0,0,1e-290});
  require(s.ok&&s.values.size()==2&&s.values[0]==1e100&&s.values[1]==1e-290);
  // The specialised route must retain the worker's four-input contract.
  using mtb::math10::Values;
  auto reject=[](const Values& input){
    const auto r=mtb::math10::run(14,input);
    require(!r.ok && r.values.empty() && r.error=="Invalid input or numerical failure");
  };
  reject({}); reject({1,2,3}); reject({1,2,3,4,5});
  const double inf=std::numeric_limits<double>::infinity();
  const double nan=std::numeric_limits<double>::quiet_NaN();
  for(int i=0;i<4;++i){
    Values a(4,0.);
    for(double x:{inf,-inf,nan,std::nextafter(1e100,inf),std::nextafter(-1e100,-inf)}){
      a[i]=x;
      reject(a);
    }
    a[i]=-1e100;
    const auto r=mtb::math10::run(14,a);
    require(r.ok && r.values==Values{1e100,0.});
  }
  require(mod12::log_pair(0,-40)==std::exp(-40.));
  for(int i=1;i<=128;++i){
    const double x=i/64.;
    auto result=mod12::sinkhorn_log_domain<double>({.5,.5},{.5,.5},{0,x,x,0},.5,1e-13,100);
    const double cross=.5/(1+std::exp(2*x));
    require(result.converged && std::abs(result.plan[1]-cross)<1e-14);
    require(std::abs(result.cost-2*x*cross)<1e-14);
    auto other=mod12::sinkhorn_log_domain<double>({.25,.75},{.6,.4},{0,x,.5,1},.5,1e-12,500);
    require(other.converged&&other.marginal_error<=1e-12);
  }
  auto sparse=mod12::sinkhorn_log_domain<double>({0,1},{.6,.4},{1,2,3,4},1.);
  require(sparse.converged&&sparse.plan[0]==0&&sparse.plan[1]==0);
  std::cout<<"257 transport fixtures, 2 precision checks and 27 matrix input checks passed\n";
}
