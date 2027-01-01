// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#pragma once
#include "mtbx45.hpp"
#include "preservation.hpp"
#include <functional>

namespace mtb::save::preserve {
// V80 catalogue support for bounded recovery, even when an object is missing.
codec::Pins stored_pins(const Engine &);
std::string resource_digest(const fs::path &);
void check_resource(const fs::path &);
} // namespace mtb::save::preserve
namespace mtb::resume {
using namespace save;
namespace p = save::preserve;
using p::Document;
using p::Id;
using p::Kind;
using p::Node;
struct Cursor {
  Id playhead_ms = 0, simulation_tick = 0, selected_node = 0,
     selected_asset = 0;
  ac::Studio studio = ac::Studio::Game;
  bool operator==(const Cursor &) const = default;
};
constexpr Id cursor_id = 0x4d54425245535531ull;
void remember(Document &, const Cursor &);
struct Options {
  enum class Sources { OnlyPrimary, ManualFirst, AutosaveFirst };
  Sources sources = Sources::OnlyPrimary;
  unsigned backups = 3;
  bool requireIndex = false;
  std::string receipt; // optional out-of-band ReCore revision
  std::uintmax_t manifestLimit = 64ull << 20, resourceLimit = 128ull << 30;
  size_t nodeLimit = 100000;
};
struct Issue {
  fs::path file;
  std::string problem;
};
struct Progress {
  Control control;
  std::atomic<unsigned> attempts{0};
  std::atomic<size_t> files{0}, bound{0};
};
using Matrix = std::array<double, 16>;
struct Runtime {
  Cursor cursor;
  std::vector<Id> order;
  std::map<Kind, std::vector<Id>> kinds;
  std::map<Id, Matrix> world;
  std::map<Id, std::vector<Id>> uses;
  std::array<std::vector<Id>, 8> outputs;
  std::set<std::string> knowledge;
  std::map<Id, std::unique_ptr<physics45::Runtime>> physics;
  // Node IDs refer to authoritative V80 records. Large arrays stay there.
  std::vector<Id> active(const Document &, Kind, double time) const;
};
struct Stamp {
  fs::file_time_type modified;
  std::uintmax_t size;
  // Distinguish a restored copy from the original without re-reading large assets.
  std::uint64_t volume = 0, object = 0, changed = 0, fraction = 0;
  bool operator==(const Stamp &) const = default;
};
struct Workspace {
  p::Project project;
  Runtime runtime;
  fs::path source;
  std::map<fs::path, Stamp> snapshot;
  std::vector<fs::path> absentCompanions;
  unsigned version = 0;
  bool recovered = false;
  std::string revisionDigest, editorSettings;
  // Host-specific staged resources, e.g. physics and rendering objects.
  std::shared_ptr<void> host;
  const Node &node(Id id) const { return project.edits.nodes.at(id); }
  std::vector<char> range(Id asset, std::uintmax_t offset, size_t bytes) const;
  bool unchanged() const;
};
using Session = std::unique_ptr<Workspace>;
using Binder = std::function<bool(Workspace &)>;
struct Attempt {
  Session next;
  std::vector<Issue> issues;
  std::shared_ptr<Progress> progress;
};
// Stage privately. Install only on the owning thread after the host has
// finished constructing independent resources in the proposed workspace.
Attempt stage(const fs::path &, Options = {}, std::shared_ptr<Progress> = {});
bool install(Session &, Attempt &, const Binder & = {});
class Worker {
  std::future<Attempt> task;
  std::shared_ptr<Progress> status;
  std::uint64_t requested = 0;

public:
  std::vector<Issue> issues;
  bool start(fs::path, std::uint64_t revision, Options = {});
  bool cancel();
  bool busy() const { return task.valid(); }
  std::shared_ptr<const Progress> progress() const { return status; }
  Result finish(Session &, std::uint64_t current, bool wait = false,
                const Binder & = {});
  ~Worker() { cancel(); }
};
// Search only a selected resource directory. Never modify the original.
struct Repair {
  size_t kept = 0, relinked = 0, examined = 0;
};
Repair repair(const fs::path &manifest, const fs::path &search,
              const fs::path &fresh, Control &, Options = {});
Attempt revision(const History &, const std::string &, const fs::path &fresh,
                 Options = {});
} // namespace mtb::resume
