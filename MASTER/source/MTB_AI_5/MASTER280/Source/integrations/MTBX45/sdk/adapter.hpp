#pragma once
#include "runtime.hpp"
#include <functional>
#include <map>
namespace mtbx::core {
class AdapterRuntime {
public:
 using Step=std::function<void(std::vector<RotatingSphere>&,ContactCache&,Vec,double,const BackendSettings&)>;
private:
 Runtime native_;
 std::map<std::string,Step> adapters_;
 std::string selected_;
public:
 Runtime& native() noexcept {return native_;}
 void register_adapter(std::string name,Step step){
  if(name.empty()||!step||!adapters_.emplace(std::move(name),std::move(step)).second) throw std::invalid_argument("adapter registration");
 }
 void select(const std::string& name){if(!name.empty()&&!adapters_.contains(name))throw std::invalid_argument("unknown adapter");selected_=name;}
 const std::string& selected() const noexcept{return selected_;}
 enum class Recovery { Native, External, Fallback };
 struct StepReport { Recovery route; std::string failed_adapter; std::string diagnostic; };
 // Opt-in recovery; invalid caller inputs and allocation failures propagate.
 StepReport step_with_fallback(std::vector<RotatingSphere>& bodies,ContactCache& cache,Vec g,double dt) {
  if(!std::isfinite(dt)||dt<=0||!finite(g))throw std::invalid_argument("step inputs");
  if(selected_.empty()){step(bodies,cache,g,dt);return {Recovery::Native,{},{}};}
  StepReport report{Recovery::Fallback,selected_,{}};
  try {step(bodies,cache,g,dt);return {Recovery::External,{},{}};}
  catch(const std::bad_alloc&){throw;}
  catch(const std::exception& e){report.diagnostic=e.what();}
  catch(...){report.diagnostic="unknown adapter exception";}
  auto b=bodies;auto c=cache;
  native_.step(b,c,g,dt);
  bodies.swap(b);using std::swap;swap(cache,c);selected_.clear();
  return report;
 }
 void step(std::vector<RotatingSphere>& bodies,ContactCache& cache,Vec g,double dt) const {
  if(!std::isfinite(dt)||dt<=0||!std::isfinite(g.x)||!std::isfinite(g.y)||!std::isfinite(g.z))throw std::invalid_argument("step inputs");
  if(selected_.empty()){native_.step(bodies,cache,g,dt);return;}
  auto b=bodies;auto c=cache;
  adapters_.at(selected_)(b,c,g,dt,native_.settings());
  std::set<std::uint64_t> ids;
  for(const auto& x:b){
   const auto& y=x.sphere.body;
   if(!ids.insert(x.sphere.id).second||!std::isfinite(x.sphere.radius)||x.sphere.radius<=0||!finite(y.position)||!finite(y.velocity)||!finite(x.sphere.force)||!std::isfinite(y.inverseMass)||y.inverseMass<0||!finite(x.angular.velocity)||!std::isfinite(x.angular.inverseInertia)||x.angular.inverseInertia<0)throw std::invalid_argument("invalid adapter output");
   inverse_inertia_world(x.inertia,x.angular.orientation,{});
  }
  if(c.frame_active())throw std::invalid_argument("unfinished contact frame");
  bodies.swap(b);using std::swap;swap(cache,c);
 }
};
}
