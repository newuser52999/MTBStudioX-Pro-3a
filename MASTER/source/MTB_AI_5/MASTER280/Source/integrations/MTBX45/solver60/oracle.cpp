// © 2026 MTBSTUDIOX
#include "solver.hpp"
#include <cmath>
#include <iostream>
#include <random>
using namespace mtb::physics45;
using namespace mtb::physics45::advanced;
int main() {
  std::mt19937 rng(166);
  auto random = [&] {
    return double(rng()) / double(std::mt19937::max()) * 2 - 1;
  };
  unsigned failure = 0, mismatch = 0, overlaps = 0;
  double maxError = 0;
  for (unsigned i = 0; i < 5000; ++i) {
    Collider x, y;
    x.shape = y.shape = Shape::OrientedBox;
    Body a{}, b{};
    a.sphere = {1, {}, 1, {}};
    b.sphere = {2, {}, 1, {}};
    auto pose = [&](Body &z, Collider &c) {
      z.angular.orientation = {random(), random(), random(), random()};
      c.half = {.6 + .4 * random(), .6 + .4 * random(), .6 + .4 * random()};
      z.sphere.body.position = {random(), random(), random()};
    };
    pose(a, x);
    pose(b, y);
    auto ref = collision(a, x, b, y);
    overlaps += ref.depth > 0;
    auto hull = [](Collider &c) {
      c.shape = Shape::Hull;
      for (int i : {-1, 1})
        for (int j : {-1, 1})
          for (int k : {-1, 1})
            c.vertices.push_back({i * c.half.x, j * c.half.y, k * c.half.z});
    };
    hull(x);
    hull(y);
    try {
      auto hit = collision(a, x, b, y);
      double err = std::abs(hit.depth - ref.depth);
      maxError = std::max(err, maxError);
      if (!std::isfinite(err) || err > 1e-7 ||
          (ref.depth > 0) != (hit.depth > 0))
        ++mismatch;
    } catch (...) {
      ++failure;
    }
  }
  std::cout << "Rotated cuboids vs SDK SAT, seed 166, 5000 pairs. Penetrating "
            << overlaps << ", mismatches " << mismatch << ", solver refusals "
            << failure << ", maximum depth error " << maxError << "\n";
  return mismatch || failure || !overlaps;
}
