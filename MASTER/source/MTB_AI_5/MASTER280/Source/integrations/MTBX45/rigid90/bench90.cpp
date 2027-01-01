// © 2026 MTBSTUDIOX
#include "rigid.hpp"
#include <chrono>
#include <ctime>
#include <iostream>
using namespace mtb::physics45;
using namespace mtb::physics45::advanced;
int main() {
  std::cout << "edition,bodies,links,samples,p50_ms,p95_ms,p99_ms,wall_over_"
               "budget,cpu_over_budget,peak_anchor_error\n";
  for (int k = 0; k < 3; k++)
    for (unsigned count : {32u, 128u}) {
      Scene v;
      Setup o;
      Config c;
      c.solver.backend = Mode(k);
      c.solver.iterations = 16;
      c.workers = 2;
      o.dynamics.enabled = true;
      o.dynamics.midpoint = true;
      o.contact.enabled = true;
      for (unsigned i = 0; i < count; i++) {
        unsigned level = i % 8;
        Body b{};
        b.sphere = {i + 1,
                    {{3. * (i / 8), -double(level), 0}, {}, level ? 1. : 0.},
                    .15,
                    {}};
        if (level) {
          Link j;
          j.a = i;
          j.b = i + 1;
          j.anchorA = {0, -.5, 0};
          j.anchorB = {0, .5, 0};
          j.kind = level % 2 ? Mechanism::Hinge : Mechanism::ConeTwist;
          j.axis = {0, 0, 1};
          j.lower = -.7;
          j.upper = .7;
          j.cone = .5;
          o.dynamics.links.push_back(j);
          if (level == 7)
            b.sphere.body.velocity.x = .25;
        }
        v.push_back(b);
      }
      Runtime r;
      if (!r.open(c, v) || !r.configure_solver(o))
        return 1;
      std::vector<double> times;
      unsigned cpuMiss = 0;
      double peak = 0;
      for (unsigned i = 1; i <= 320; i++) {
        auto cpu = std::clock();
        auto start = std::chrono::steady_clock::now();
        if (!r.advance(i, 8333334))
          return 2;
        auto end = std::chrono::steady_clock::now();
        auto used = double(std::clock() - cpu) / CLOCKS_PER_SEC;
        if (i <= 20)
          continue;
        cpuMiss += used > 1. / 120;
        times.push_back(
            std::chrono::duration<double, std::milli>(end - start).count());
        auto scene = r.bodies();
        for (const auto &j : o.dynamics.links) {
          auto &a = scene[j.a - 1];
          auto &b = scene[j.b - 1];
          double gap = norm((pos(a) - pos(b)) +
                            (rotate(a, j.anchorA) - rotate(b, j.anchorB)));
          if (!std::isfinite(gap))
            return 3;
          peak = std::max(peak, gap);
        }
      }
      std::sort(times.begin(), times.end());
      std::cout << k + 1 << ',' << count << ',' << o.dynamics.links.size()
                << ",300," << times[149] << ',' << times[284] << ','
                << times[296] << ','
                << std::count_if(times.begin(), times.end(),
                                 [](double t) { return t > 1000. / 120; })
                << ',' << cpuMiss << ',' << peak << std::endl;
      if (peak > .02 || r.stats().ticks != 320)
        return 4;
    }
}
