#pragma once
#include "calibration.hpp"
namespace mtbx::core {
// Frame-boundary settings owner; caller serializes access.
class RuntimeSettings {
 PhysicsSettings active_{};
 std::vector<WorkerSample> samples_;
public:
 const PhysicsSettings& active() const noexcept { return active_; }
 void apply(const PhysicsSettings& next, std::vector<WorkerSample> samples={}) {
  validate_settings(next);
  (void)choose_workers(samples,next.workers);
  active_=next; samples_.swap(samples);
 }
 unsigned workers() const { return active_.automatic_workers?choose_workers(samples_,active_.workers):active_.workers; }
 void step(std::vector<ExpandedBody>& bodies,ContactCache& cache,ExpandedWorkspace& workspace,ExpandedDiagnostics* diagnostics=nullptr) const {
  step_configured(bodies,cache,workspace,active_,samples_,diagnostics);
 }
};
}
