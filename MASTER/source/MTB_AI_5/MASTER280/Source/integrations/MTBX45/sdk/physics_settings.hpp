#pragma once
#include "tuning.hpp"
namespace mtbx::core {
struct PhysicsSettings { Vec gravity{0,-9.81,0}; double timestep=1.0/120, restitution=0.2; unsigned iterations=4, workers=1; bool automatic_workers=false; };
inline void validate_settings(const PhysicsSettings& s){
 if(!finite(s.gravity)||!std::isfinite(s.timestep)||s.timestep<=0||s.timestep>0.1||!std::isfinite(s.restitution)||s.restitution<0||s.restitution>1||s.iterations<1||s.iterations>64||s.workers<1||s.workers>64)throw std::invalid_argument("physics settings");
}
inline void step_configured(std::vector<ExpandedBody>& bodies,ContactCache& cache,ExpandedWorkspace& workspace,const PhysicsSettings& s,const std::vector<WorkerSample>& samples={},ExpandedDiagnostics* diagnostics=nullptr){
 validate_settings(s);const unsigned workers=s.automatic_workers?choose_workers(samples,s.workers):s.workers;
 step_expanded(bodies,cache,workspace,s.gravity,s.timestep,s.restitution,s.iterations,workers,diagnostics);
}
}
