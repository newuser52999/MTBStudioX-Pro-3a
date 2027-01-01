// © 2026 MTBSTUDIOX
#pragma once
#include "mtbx45.hpp"
#include "route.hpp"
#include "fighting_preview_moves.hpp"
#include <array>
#include <memory>
#include <string>

namespace mtb::fighting::v50 {
namespace ph = physics45;
using Dimension = sim_make::WorldDimension;
using Route = ph::Assistance;
using Backend = ph::Mode;
using Tick = std::uint64_t;
constexpr unsigned seats=9, history=32, max_delay=8, cpu=9;
constexpr unsigned attack=0x1000, block=0x2000, parry=0x4000, grab=0x8000;
struct Pad {
    int x=0, depth=0;             // signed fixed point, -1000..1000
    unsigned buttons=0;
    bool operator==(const Pad&) const = default;
};
using Inputs = std::array<Pad,seats>;
struct Rules {
    Route route=Route::Native;
    Backend backend=Backend::V2Pro;
    Dimension dimension=Dimension::TwoD;
    TeamSize size=TeamSize::Solo;
    unsigned health=1000, local=1, remote=0, delay=0, wave=0;
    unsigned budget_mib=32;
    double spacing=1.1;
    // One active fighter per team. Owners can change on a knockout.
    std::array<std::array<unsigned,6>,2> owner{{{{0,0,0,0,0,0}},{{cpu,cpu,cpu,cpu,cpu,cpu}}}};
    // Optional prior counts from an external read-only player profile.
    struct Prior { unsigned attacked=0, observed=0; };
    std::array<Prior,8> prior{};
};
enum class Reaction { Free, Blocking, Parrying, Stunned, Holding, Grappled, Down, Recovery, Out };
struct Actor {
    ph::Vec position{},velocity{};
    unsigned hp=0, member=0, owner=cpu;
    Tick move=0;
    sprites::AnimationControllerState animation{};
    Reaction reaction=Reaction::Free;
    HitReport hit{};
    bool parried=false, escaped=false, released=false;
};
struct Frame {
    Tick tick=0;
    RoundState round=RoundState::Ready;
    std::array<Actor,2> fighter{};
    unsigned observations=0, decisions=0, predictions=0, fallbacks=0;
    unsigned contacts=0;
    Tick phase=0;
};
// Single-writer simulation. Presentation reads snapshots; never replay live
// audio or write user profiles while resimulating corrected inputs.
class Session {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    Session();
    ~Session();
    Session(const Session&)=delete;
    Session& operator=(const Session&)=delete;
    bool start(const Rules&,ph::Kernel kernel=nullptr);
    bool step(Tick,const Inputs&);
    bool correct(Tick,unsigned remote_slot,Pad);
    Frame frame() const;
    std::string physics_checkpoint() const;
    std::string project() const;
    unsigned retained() const;
    std::array<Rules::Prior,8> learning() const;
};
}
