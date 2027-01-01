#pragma once
#include "runtime.hpp"
#include "shared/hm25.hpp"
namespace mtb::hm25::aml {
using ::mtb::math10::run;
using ::mtb::math10::command;
using ::mtb::math10::lessons;
// The numbered solvers can allocate. Run them offline. Never reduce on an
// unsuccessful module response. A range failure must be handled by the host.
inline ::mtb::hm25::Result reduce(const ::mtb::math10::Result& values,
                                 Operation op=Operation::Norm2, double tol=1e-13){
 if(!values.ok || values.values.empty() ||
    (op!=Operation::Sum && op!=Operation::Norm2))return {};
 return ::mtb::hm25::evaluate({op,values.values.data(),nullptr,values.values.size()},false,tol);
}
}
