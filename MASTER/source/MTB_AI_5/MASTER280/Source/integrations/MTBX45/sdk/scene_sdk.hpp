#pragma once
#include "unified_scene_runtime.hpp"
namespace mtbx::sdk {
inline constexpr unsigned api_version=1;
inline constexpr bool supports_api(unsigned requested) noexcept { return requested == api_version; }
// Host-owned, serialized scene session. Replacing a scene resets contacts.
class Scene {
 core::UnifiedSceneRuntime runtime_;
 std::vector<core::ExpandedBody> bodies_;
 core::ContactCache contacts_;
public:
 void configure(const core::PhysicsSettings& s,core::SceneSolver mode=core::SceneSolver::automatic,std::vector<core::WorkerSample> samples={}) {runtime_.configure(s,mode,std::move(samples));}
 void replace(std::vector<core::ExpandedBody> next){
  std::set<std::uint64_t> ids;
  for(const auto& b:next){core::expanded_bounds(b);std::visit([&](const auto& x){const auto& z=core::expanded_base(x);if(!ids.insert(z.id).second||!core::finite(z.body.velocity)||!core::finite(z.force)||!std::isfinite(z.body.inverseMass)||z.body.inverseMass<0)throw std::invalid_argument("SDK body");},b);}
  bodies_.swap(next);contacts_=core::ContactCache{};
 }
 const std::vector<core::ExpandedBody>& bodies() const noexcept{return bodies_;}
 core::SceneRuntimeReport step(){return runtime_.step(bodies_,contacts_);}
};
}
