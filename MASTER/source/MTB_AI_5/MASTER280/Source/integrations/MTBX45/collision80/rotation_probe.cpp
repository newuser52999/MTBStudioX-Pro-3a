// © 2026 MTBSTUDIOX
#include "rotation.hpp"
#include <iostream>
using namespace mtb::physics45;
using namespace mtb::physics45::advanced;
int main() {
  const double pi = std::acos(-1.), h = Runtime::step;
  Body b{};
  b.sphere = {1, {{}, {}, 1}, .05, {}};
  b.angular.velocity.z = pi / (2 * h);
  Collider g;
  g.shape = Shape::OrientedBox;
  g.half = {2, .05, .05};
  double peak = 0;
  for (unsigned k = 0; k < 512; k++) {
    double L = .5 + .002 * k;
    auto hit = contact::rotation_cast({0, L, 0}, {}, .1, b, g, h, 1e-14);
    if (!hit)
      return 1;
    double ref = std::acos(.15 / L) * 2 / pi;
    peak = std::max(peak, std::abs(hit->time - ref));
    if (contact::rotation_cast({0, L, 3}, {}, .1, b, g, h))
      return 2;
  }
  g.shape = Shape::Capsule;
  g.segment = 2;
  auto hit = contact::rotation_cast({1, 0, 0}, {}, .1, b, g, h, 1e-14);
  if (!hit || std::abs(hit->time - std::acos(.15) * 2 / pi) > 1e-13)
    return 3;
  b.angular.velocity = {};
  b.sphere.body.velocity = {120, 0, 0};
  auto moving = contact::rotation_cast({1, 0, 0}, {}, .1, b, g, h);
  if (!moving || std::abs(moving->time - .85) > 1e-13)
    return 4;
  std::cout << "512 rotating box hits, 512 misses, one rotating and one "
               "translating capsule. Maximum box time-fraction error "
            << peak << "\n";
  return peak > 1e-13 ? 5 : 0;
}
