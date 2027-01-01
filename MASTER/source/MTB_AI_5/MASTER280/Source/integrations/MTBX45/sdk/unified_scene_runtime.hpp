#pragma once
#include "memory_diagnostics.hpp"
#include "continuous_scene.hpp"
namespace mtbx::core {
enum class SceneSolver { discrete, continuous, automatic, external };
struct SceneRuntimeReport { SceneSolver solver; MemoryDiagnostics memory; std::optional<ExpandedDiagnostics> discrete; };
// Owns persistent workspace; calls must be serialized by the host.
class UnifiedSceneRuntime {
 RuntimeSettings settings_;
 ExpandedWorkspace workspace_;
 SceneSolver mode_=SceneSolver::automatic;
public:
 void configure(const PhysicsSettings& s,SceneSolver mode,std::vector<WorkerSample> samples={}) {
  if(mode!=SceneSolver::discrete&&mode!=SceneSolver::continuous&&mode!=SceneSolver::automatic)throw std::invalid_argument("solver mode");
  settings_.apply(s,std::move(samples)); mode_=mode;
 }
 SceneRuntimeReport step(std::vector<ExpandedBody>& b,ContactCache& c) {
  auto selected=mode_;
  if(selected==SceneSolver::automatic){selected=SceneSolver::continuous;for(const auto& x:b)if(!std::holds_alternative<SphereBody>(x)&&!std::holds_alternative<BoxBody>(x)){selected=SceneSolver::discrete;break;}}
  std::optional<ExpandedDiagnostics> d;
  if(selected==SceneSolver::continuous){const auto& s=settings_.active();step_continuous(b,c,s.gravity,s.timestep,s.restitution);}
  else {d.emplace();settings_.step(b,c,workspace_,&*d);}
  return {selected,memory_diagnostics(b,c,workspace_),d};
 }
};
}
