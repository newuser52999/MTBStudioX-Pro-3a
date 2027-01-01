#pragma once
#include "shared/hm25.hpp"
#include <span>
#include <utility>
#include <array>
#include <cstdint>
#include "mtb/mod01_high_precision.hpp"
#include "mtb/mod02_interval.hpp"
#include "mtb/mod03_remez_chebyshev.hpp"
#include "mtb/mod04_sparse_solvers.hpp"
#include "mtb/mod05_multigrid_adaptive.hpp"
#include "mtb/mod06_constrained_opt.hpp"
#include "mtb/mod07_lie_groups.hpp"
#include "mtb/mod08_differential_geometry.hpp"
#include "mtb/mod09_autodiff.hpp"
#include "mtb/mod10_variational_calculus.hpp"
#include "mtb/mod11_pde_solvers.hpp"
#include "mtb/mod12_optimal_transport.hpp"
#include "mtb/mod13_bayesian_inference.hpp"
#include "mtb/mod14_tensor_decomposition.hpp"
#include "mtb/mod15_spectral_wavelets.hpp"
#include "mtb/mod16_stochastic_sim.hpp"
#include "mtb/mod17_numerical_stability.hpp"
#include "mtb/mod18_adaptive_precision.hpp"
#include "mtb/mod19_physical_simulation.hpp"
#include "mtb/mod20_ai_math_verification.hpp"
namespace mtb::hm25::aml {
namespace mod01 = ::mtb::math::mod01;
namespace mod02 = ::mtb::math::mod02;
namespace mod03 = ::mtb::math::mod03;
namespace mod04 = ::mtb::math::mod04;
namespace mod05 = ::mtb::math::mod05;
namespace mod06 = ::mtb::math::mod06;
namespace mod07 = ::mtb::math::mod07;
namespace mod08 = ::mtb::math::mod08;
namespace mod09 = ::mtb::math::mod09;
namespace mod10 = ::mtb::math::mod10;
namespace mod11 = ::mtb::math::mod11;
namespace mod12 = ::mtb::math::mod12;
namespace mod13 = ::mtb::math::mod13;
namespace mod14 = ::mtb::math::mod14;
namespace mod15 = ::mtb::math::mod15;
namespace mod16 = ::mtb::math::mod16;
namespace mod17 = ::mtb::math::mod17;
namespace mod18 = ::mtb::math::mod18;
namespace mod19 = ::mtb::math::mod19;
namespace mod20 = ::mtb::math::mod20;
enum class Module {
  high_precision=1,
  interval=2,
  remez_chebyshev=3,
  sparse_solvers=4,
  multigrid_adaptive=5,
  constrained_opt=6,
  lie_groups=7,
  differential_geometry=8,
  autodiff=9,
  variational_calculus=10,
  pde_solvers=11,
  optimal_transport=12,
  bayesian_inference=13,
  tensor_decomposition=14,
  spectral_wavelets=15,
  stochastic_sim=16,
  numerical_stability=17,
  adaptive_precision=18,
  physical_simulation=19,
  ai_math_verification=20,
};
// Caller supplies the output buffer. The producer runs once per element.
// Guarded reductions are explicit. Native module calls keep their original types.
template<Module M> struct Pipeline {
 static_assert(int(M)>=1 && int(M)<=20);
 static constexpr Module source=M;
 template<typename Producer>
 static Result compute(std::span<double> out,Producer&& produce,
                       Operation op=Operation::Sum,bool realtime=false,
                       std::span<const double> weights={},double tolerance=1e-13){
  if(out.empty() || (op!=Operation::Sum && op!=Operation::Dot && op!=Operation::Norm2)
    || (op==Operation::Dot ? weights.size()!=out.size() : !weights.empty())
    || !std::isfinite(tolerance) || tolerance<=0) return {};
  if(out.size()>(realtime?max_rt_values:max_offline_values)){
   Result r{}; r.status=Status::TooLarge;return r;
  }
  if(!weights.empty()){
   auto x=reinterpret_cast<std::uintptr_t>(out.data()),y=reinterpret_cast<std::uintptr_t>(weights.data());
   if((x>y?x-y:y-x)<out.size_bytes())return {};
  }
  for(std::size_t i=0;i<out.size();++i)out[i]=produce(i);
  return ::mtb::hm25::evaluate({op,out.data(),weights.data(),out.size()},realtime,tolerance);
 }
 // For parity checks that explicitly need both tiers on the same data.
 // Normal engine calls still use compute(). A stateful producer runs once.
 template<typename Producer>
 static std::array<Result,2> paired(std::span<double> out,Producer&& produce,
                          Operation op=Operation::Sum,
                          std::span<const double> weights={},double tolerance=1e-13){
  if(out.size()>max_rt_values){
   Result r{};r.status=Status::TooLarge;return {r,r};
  }
  const auto first=compute(out,std::forward<Producer>(produce),op,false,weights,tolerance);
  if(!first.usable())return {first,Result{}};
  return {first,::mtb::hm25::evaluate({op,out.data(),weights.data(),out.size()},true,tolerance)};
 }
};
}
