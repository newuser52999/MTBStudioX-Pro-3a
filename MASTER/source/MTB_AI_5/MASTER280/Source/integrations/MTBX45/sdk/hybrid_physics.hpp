#pragma once
#include "scene_sdk.hpp"
#include "runtime_config.hpp"
#include "calibration_profile.hpp"
#include <memory>
#include <functional>
namespace mtbx::hybrid {
enum class PhysicsBackend { mtbx_automatic, mtbx_discrete, mtbx_continuous, external };
enum class Engine { fighting, platformer, survival_horror, sim_make };
// Each host engine owns an independent session. Calls are serialized by host.
class Physics {
public:
 using ExternalStep=std::function<void(std::vector<core::ExpandedBody>&,const core::PhysicsSettings&)>;
private:
 ExternalStep external_;
 bool external_selected_=false;
 Engine engine_;
 sdk::Scene scene_;
 core::RuntimeConfig config_{};
 std::vector<core::WorkerSample> samples_;
 std::optional<core::SceneRuntimeReport> last_report_;
public:
 explicit Physics(Engine engine):engine_(engine){switch(engine){case Engine::fighting:case Engine::platformer:case Engine::survival_horror:case Engine::sim_make:break;default:throw std::invalid_argument("engine");}}
 Engine engine() const noexcept{return engine_;}
 void configure(const core::PhysicsSettings& settings,core::SceneSolver solver=core::SceneSolver::automatic){scene_.configure(settings,solver);external_selected_=false;config_={settings,solver};samples_.clear();}
 void configure_profile(const core::PhysicsSettings& settings,const std::string& profile,core::SceneSolver solver=core::SceneSolver::automatic){auto samples=core::decode_calibration(profile);scene_.configure(settings,solver,samples);external_selected_=false;config_={settings,solver};samples_=std::move(samples);}
 static bool available(PhysicsBackend b) noexcept {return b==PhysicsBackend::mtbx_automatic||b==PhysicsBackend::mtbx_discrete||b==PhysicsBackend::mtbx_continuous;}
 void register_external(ExternalStep step){if(!step||external_selected_)throw std::invalid_argument("external registration");external_=std::move(step);}
 bool backend_available(PhysicsBackend b) const noexcept{return available(b)||(b==PhysicsBackend::external&&bool(external_));}
 PhysicsBackend backend() const noexcept {if(external_selected_)return PhysicsBackend::external;switch(config_.solver){case core::SceneSolver::discrete:return PhysicsBackend::mtbx_discrete;case core::SceneSolver::continuous:return PhysicsBackend::mtbx_continuous;default:return PhysicsBackend::mtbx_automatic;}}
 void select_backend(PhysicsBackend b){
  if(!backend_available(b))throw std::invalid_argument("backend unavailable");
  if(b==PhysicsBackend::external){external_selected_=true;last_report_.reset();return;}
  auto solver=b==PhysicsBackend::mtbx_discrete?core::SceneSolver::discrete:b==PhysicsBackend::mtbx_continuous?core::SceneSolver::continuous:core::SceneSolver::automatic;
  scene_.configure(config_.settings,solver,samples_);config_.solver=solver;external_selected_=false;
 }
 std::string export_config() const{if(external_selected_)throw std::logic_error("external config not portable");return core::encode_config(config_);}
 void import_config(const std::string& data){auto c=core::decode_config(data);configure(c.settings,c.solver);}
 void load(std::vector<core::ExpandedBody> bodies){scene_.replace(std::move(bodies));last_report_.reset();}
 core::SceneRuntimeReport tick(){if(external_selected_){auto next=scene_.bodies();external_(next,config_.settings);if(next.size()!=scene_.bodies().size())throw std::invalid_argument("external topology");for(std::size_t i=0;i<next.size();++i){auto id=[](const auto& x){return core::expanded_base(x).id;};if(next[i].index()!=scene_.bodies()[i].index()||std::visit(id,next[i])!=std::visit(id,scene_.bodies()[i]))throw std::invalid_argument("external topology");}scene_.replace(std::move(next));core::SceneRuntimeReport report{core::SceneSolver::external,core::memory_diagnostics(scene_.bodies(),core::ContactCache{},core::ExpandedWorkspace{}),std::nullopt};last_report_=report;return report;}auto report=scene_.step();last_report_=report;return report;}
 const std::optional<core::SceneRuntimeReport>& last_report() const noexcept{return last_report_;}
 const std::vector<core::ExpandedBody>& bodies() const noexcept{return scene_.bodies();}
};
}
