// © 2026 MTBSTUDIOX
#include "mtbx45.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
using namespace mtb::physics45;
using namespace mtb::physics45::advanced;
int main() {
  std::cout << "provider,bodies,springs,ticks,accepted_ticks,fallback_ticks,"
               "p50_ms,p99_ms,over_budget,max_final_length_error\n";
  for (unsigned mode = 0; mode < 3; mode++)
    for (unsigned count : {32u, 128u}) {
      Config cfg;
      cfg.gravity = {};
      cfg.solver.backend = Mode(mode);
      cfg.solver.iterations = 20;
      Setup o;
      Scene v;
      for (unsigned i = 0; i < count; i++) {
        Body a{};
        a.sphere = {
            i + 1, {{double(i) * 1.001, 0, 0}, {}, i ? 1. : 0.}, .2, {}};
        v.push_back(a);
        if (i)
          o.joints.push_back({i, i + 1, JointKind::Spring, 1,
                              Runtime::step * Runtime::step, 40});
      }
      Runtime r;
      if (!r.open(cfg, v) || !r.configure_solver(o))
        return 1;
      std::vector<double> times;
      int accepted = 0, fallback = 0;
      for (unsigned frame = 1; frame <= 320; frame++) {
        if (!r.set_force(count, {frame % 40 < 20 ? .2 : -.2, 0, 0}))
          return 2;
        auto start = std::chrono::steady_clock::now();
        if (!r.advance(frame, 8333334))
          return 3;
        auto stop = std::chrono::steady_clock::now();
        if (frame > 20) {
          times.push_back(
              std::chrono::duration<double, std::milli>(stop - start).count());
          auto d = r.solver_state()->last;
          accepted += d.networkSteps > 0;
          fallback += d.networkFallbacks > 0;
        }
      }
      std::sort(times.begin(), times.end());
      auto bodies = r.bodies();
      double drift = 0;
      for (unsigned i = 1; i < count; i++) {
        double dx = bodies[i].sphere.body.position.x -
                    bodies[i - 1].sphere.body.position.x;
        if (!std::isfinite(dx))
          return 4;
        drift = std::max(drift, std::abs(dx - 1));
      }
      std::cout << mode + 1 << ',' << count << ',' << count - 1 << ",300,"
                << accepted << ',' << fallback << ',' << times[149] << ','
                << times[296] << ','
                << std::count_if(times.begin(), times.end(),
                                 [](double ms) { return ms > 1000. / 120; })
                << ',' << drift << std::endl;
      if (!accepted || drift > .01 || bodies[0].sphere.body.position.x != 0)
        return 5;
    }
}
