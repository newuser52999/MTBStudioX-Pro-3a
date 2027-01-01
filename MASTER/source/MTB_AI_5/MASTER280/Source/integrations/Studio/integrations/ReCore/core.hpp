// © 2026 MTBSTUDIOX. Private extension. Existing Clone Mode stays independent.
#pragma once
#include <functional>
#include <map>
#include <mtb/ai/clone_workflow.hpp>
#include <mtb/ai/resource_budget_ledger.hpp>
#include <rc_input/clone_provider.hpp>
#include <set>
#include <stdexcept>
#include <stop_token>
namespace mtb::recore {
namespace fs = std::filesystem;
using Mode = rc_input::Mode;
using Scope = rc_input::Scope;
using Item = rc_plan::SourceItem;
using Ledger = resources::ResourceBudgetLedger;
using Hashes = std::map<std::string, std::string>;
enum class Studio { Game, Asset, Animation, Movie, Simulation };
enum class Profile { Racing, Horror, Platformer, Fighting, Simulation, FPS };
enum class Engine {
  Character,
  Shape,
  Text3D,
  Stage,
  Asset,
  Video,
  Movie,
  Music
};
enum class Device { CPU, Radeon, NPU };
struct Route {
  Studio studio = Studio::Asset;
  Profile profile = Profile::Platformer;
  Engine engine = Engine::Asset;
};
inline void check(bool ok, const std::string &msg) {
  if (!ok)
    throw std::runtime_error(msg);
}
std::string sha(const fs::path &);
std::string read(const fs::path &, size_t limit);
void write(const fs::path &, std::string_view);
void safe(const std::string &relative);
void inspect(const fs::path &);
struct Edit {
  std::string id;
  // Empty input permits a provider to generate the replacement from the
  // original alone.
  std::string replacement;
};
struct Job {
  rc_input::Request request;
  std::string sourceId, revision, targetId;
  std::vector<Item> inventory;
  std::vector<Edit> edits;
  Route route;
  bool keepContext = false;
  size_t maxBuffer = 16 * 1024 * 1024;
  unsigned workers = 2;
  std::stop_token stop;
};
using Transform = std::function<std::string(
    Route, std::string_view, std::string_view, std::string_view)>;
using Validator = std::function<bool(std::string_view, std::string_view)>;
struct Host {
  Ledger &ledger;
  Transform localAI, onlineAI, accelerated;
  Validator validate;
  Device device = Device::CPU;
  bool paid = false, approveCost = false;
  // Only the V9 adapter updates project metadata after the other assets have
  // been validated.
  std::string projectFile;
  std::function<void(const fs::path &, const Hashes &, const Hashes &)>
      updateProject;
};
struct Plan {
  rc_plan::ClonePlan files;
  std::map<std::string, std::string> keys;
  std::set<std::string> selected;
};
Plan preview(const Job &);
struct Revision {
  fs::path root;
  std::string seal;
  unsigned fallbacks = 0;
};
Revision commit(const Job &, const Host &);
bool verify(const Revision &);
class History {
  std::vector<Revision> versions;
  size_t at = 0;

public:
  void accept(Revision r);
  const Revision &current() const;
  const Revision &move(int direction);
};
} // namespace mtb::recore
