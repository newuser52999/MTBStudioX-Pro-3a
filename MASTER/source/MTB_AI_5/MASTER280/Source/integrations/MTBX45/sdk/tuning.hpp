#pragma once
#include "expanded_scene.hpp"
namespace mtbx::core {
struct WorkerSample { unsigned workers; double milliseconds; };
inline unsigned choose_workers(const std::vector<WorkerSample>& samples, unsigned limit=64){
 if(limit<1||limit>64)throw std::invalid_argument("worker limit");
 unsigned best=1; double cost=std::numeric_limits<double>::infinity();
 for(auto s:samples){if(s.workers<1||s.workers>64||!std::isfinite(s.milliseconds)||s.milliseconds<0)throw std::invalid_argument("sample");if(s.workers<=limit&&(s.milliseconds<cost||(s.milliseconds==cost&&s.workers<best))){best=s.workers;cost=s.milliseconds;}}
 return best;
}
inline void step_tuned(std::vector<ExpandedBody>& bodies,ContactCache& cache,ExpandedWorkspace& workspace,Vec gravity,double dt,double e,const std::vector<WorkerSample>& samples,unsigned iterations=4,unsigned limit=64,ExpandedDiagnostics* diagnostics=nullptr){
 step_expanded(bodies,cache,workspace,gravity,dt,e,iterations,choose_workers(samples,limit),diagnostics);
}
}
