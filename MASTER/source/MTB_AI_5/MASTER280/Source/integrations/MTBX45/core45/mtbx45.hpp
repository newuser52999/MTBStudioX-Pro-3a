// © 2026 MTBSTUDIOX
#pragma once
#include "backend.hpp"
#include "types.hpp"
#include "settings.hpp"
#include "sim_make_engine_registry.hpp"
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
namespace mtb::physics45 {
namespace sdkcore = ::mtbx::core;
using Body = sdkcore::RotatingSphere;
using Scene = std::vector<Body>;
using Mode = sdkcore::Backend;
using Vec = sdkcore::Vec;
using Profile = sim_make::EngineId;
using Kernel = sdkcore::RangeKernel;
enum class Studio : unsigned { Game, Asset, Animation, Movie, Simulation };
enum class Assistance : unsigned { Native, LocalAI, Hybrid };
struct Config {
  sim_make::ProjectSetup project{"MTBX"};
  Studio studio = Studio::Game;
  Assistance assistance = Assistance::Native;
  sdkcore::BackendSettings solver{};
  Vec gravity{0, -9.81, 0};
  unsigned workers = 1, wave = 0, remote_players = 0;
  std::uint64_t budget_bytes = 256ull << 20;
};
struct Stats {
  std::uint64_t frame = 0, ticks = 0, phase = 0;
  unsigned accepted = 0, rejected = 0, parallel = 0;
  std::size_t contacts = 0;
  double interpolation() const { return double(phase) * 1.e-9; }
};
// Suggestions may change persistent body force only. Invoke explicitly and
// record the accepted force as input when replaying a model-assisted session.
using Advisor = std::function<std::optional<Vec>(Studio, Profile, std::uint64_t,
                                                 const Body &)>;
// Advice can tune the iteration budget only inside caller-supplied limits.
using Tuner=std::function<std::optional<unsigned>(Mode,Stats,advanced::Diagnostics)>;
class Runtime final {
  struct Impl;
  std::unique_ptr<Impl> p;

public:
  Runtime();
  ~Runtime();
  Runtime(const Runtime &) = delete;
  Runtime &operator=(const Runtime &) = delete;
  static constexpr double step = 1.0 / 120;
  static constexpr unsigned max_bodies = 1024;
  static std::uint64_t estimate(std::size_t n) noexcept;
  bool open(const Config &, Scene, Kernel = nullptr);
  bool open_v9(std::string_view project, Config physics, Scene,
               Kernel = nullptr);
  bool switch_to(Mode);
  bool configure_solver(advanced::Setup);
  bool tune_iterations(unsigned minimum,unsigned maximum,const Tuner&);
  bool clear_solver();
  std::optional<advanced::State> solver_state() const;
  bool close();
  bool active() const;
  Config config() const;
  Stats stats() const;
  Scene bodies() const;
  bool advance(std::uint64_t frame, std::uint64_t elapsed_ns);
  bool impulse(std::uint64_t id,Vec worldImpulse,Vec worldOffset={});
  bool set_force(std::uint64_t id, Vec force);
  bool suggest(std::uint64_t id, const Advisor &);
  bool add_stage(const stage::PhysicsBodyState &);
  bool read_stage(std::uint64_t, stage::PhysicsBodyState &) const;
  bool remove_stage(std::uint64_t);
  bool velocity(std::uint64_t, double, double);
  std::string project_v9() const;
  std::string checkpoint() const;
  bool recover(std::string_view, Kernel = nullptr);
};
#ifdef MTBX_HIP
bool hip_ranges(const double *, const double *, unsigned *, unsigned, unsigned);
#endif
} // namespace mtb::physics45
