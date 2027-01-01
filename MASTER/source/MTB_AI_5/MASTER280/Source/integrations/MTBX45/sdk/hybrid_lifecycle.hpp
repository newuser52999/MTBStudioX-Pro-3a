#pragma once
#include "hybrid_physics.hpp"
#include <array>
namespace mtbx::hybrid {
// Serialized host ownership; closing a session invalidates its references.
class Sessions {
 std::array<std::unique_ptr<Physics>,4> slots_{};
 static std::size_t index(Engine e){switch(e){case Engine::fighting:return 0;case Engine::platformer:return 1;case Engine::survival_horror:return 2;case Engine::sim_make:return 3;}throw std::invalid_argument("engine");}
public:
 bool active(Engine e) const{return bool(slots_[index(e)]);}
 Physics& open(Engine e){auto& p=slots_[index(e)];if(!p)p=std::make_unique<Physics>(e);return *p;}
 Physics& get(Engine e){auto& p=slots_[index(e)];if(!p)throw std::logic_error("session closed");return *p;}
 bool close(Engine e){auto& p=slots_[index(e)];bool existed=bool(p);p.reset();return existed;}
 void close_all() noexcept{for(auto& p:slots_)p.reset();}
};
}
