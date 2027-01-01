#pragma once
#include "mtbx45.hpp"
namespace mtb::physics45::advanced {
void validate(const State &, const Scene &, const Config &);
void tick(State &, Scene &, sdkcore::ContactCache &, const Config &, double);
Hit collision(const Body &, const Collider &, const Body &, const Collider &);
} // namespace mtb::physics45::advanced
