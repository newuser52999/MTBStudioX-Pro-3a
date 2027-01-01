#pragma once
#include "physics_settings.hpp"
namespace mtbx::core {
// Benchmark isolated copies of the current scene, never advance the live scene.
inline std::vector<WorkerSample> calibrate_workers(const std::vector<ExpandedBody>& bodies,const ContactCache& cache,const PhysicsSettings& settings,unsigned frames=5){
 validate_settings(settings);if(frames<1||frames>120)throw std::invalid_argument("calibration frames");
 std::vector<WorkerSample> samples;
 for(unsigned workers=1;;workers=std::min(workers*2,settings.workers)){
  ExpandedWorkspace workspace;double total=0;
  for(unsigned i=0;i<=frames;++i){auto copy=bodies;auto contacts=cache;ExpandedDiagnostics d;step_expanded(copy,contacts,workspace,settings.gravity,settings.timestep,settings.restitution,settings.iterations,workers,&d);if(i)total+=d.elapsed_ms;}
  samples.push_back({workers,total/frames});if(workers==settings.workers)break;
 }
 return samples;
}
inline unsigned step_calibrated(std::vector<ExpandedBody>& bodies,ContactCache& cache,ExpandedWorkspace& workspace,const PhysicsSettings& settings,unsigned frames=5,ExpandedDiagnostics* diagnostics=nullptr){
 validate_settings(settings);auto samples=settings.automatic_workers?calibrate_workers(bodies,cache,settings,frames):std::vector<WorkerSample>{};
 step_configured(bodies,cache,workspace,settings,samples,diagnostics);return settings.automatic_workers?choose_workers(samples,settings.workers):settings.workers;
}
}
