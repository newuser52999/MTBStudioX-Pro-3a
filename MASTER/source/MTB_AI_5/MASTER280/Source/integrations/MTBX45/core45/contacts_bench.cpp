#include "mtbx45.hpp"
#include <chrono>
#include <iostream>
using namespace mtb::physics45;
int main() {
  std::cout << "provider,bodies,contacts_per_frame,samples,p50_ms,p95_ms,p99_"
               "ms,over_8_333ms\n";
  for (unsigned mode = 0; mode < 3; ++mode) {
    Config cfg;
    cfg.solver.backend = Mode(mode);
    cfg.gravity = {};
    cfg.solver.restitution = 1;
    Scene s;
    for (unsigned i = 0; i < 32; ++i)
      for (int sign : {-1, 1}) {
        Body b{};
        b.sphere = {s.size() + 1,
                    {{.95 * sign, 5. * i, 0}, {-1. * sign, 0, 0}, 1},
                    1,
                    {}};
        s.push_back(b);
      }
    std::vector<double> times;
    for (int i = 0; i < 110; ++i) {
      Runtime r;
      if (!r.open(cfg, s))
        return 1;
      auto start = std::chrono::steady_clock::now();
      if (!r.advance(1, 8333334))
        return 2;
      auto end = std::chrono::steady_clock::now();
      if (r.stats().contacts != 32)
        return 3;
      for (const auto &b : r.bodies())
        if (b.sphere.body.position.x * b.sphere.body.velocity.x <= 0)
          return 4;
      if (i >= 10)
        times.push_back(
            std::chrono::duration<double, std::milli>(end - start).count());
    }
    std::sort(times.begin(), times.end());
    std::cout << mode + 1 << ",64,32,100," << times[49] << ',' << times[94]
              << ',' << times[98] << ','
              << std::count_if(times.begin(), times.end(),
                               [](double t) { return t > 1000. / 120; })
              << std::endl;
  }
}
