// © 2026 MTBSTUDIOX
#include "mtbx45.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
using namespace mtb::physics45;
using namespace mtb::physics45::advanced;
int main(int argc, char **argv) {
  int mode = argc > 1 ? std::stoi(argv[1]) : -1;
  if (mode < -1 || mode > 2)
    return 10;
  std::cout
      << "provider,bodies,contacts,samples,p50_ms,p95_ms,p99_ms,over_budget\n";
  for (int k = 0; k < 3; ++k)
    for (int count : {16, 64}) {
      Config c;
      c.gravity = {0, -9.81, 0};
      c.solver.backend = Mode(k);
      c.solver.friction = .5;
      c.solver.iterations = 8;
      Setup opts;
      if (mode >= 0) {
        opts.contact.enabled = true;
        opts.contact.broad = Broad(mode);
      }
      Scene v;
      for (int i = 0; i < count; ++i) {
        Body anchor{}, moving{};
        Id id = 2 * i + 1;
        double x = 4. * i;
        anchor.sphere = {id, {{x, 0, 0}, {}, 0}, .5, {}};
        moving.sphere = {id + 1, {{x, 1, 0}, {}, 1}, .5, {}};
        opts.shapes[id].shape = Shape::Box;
        if (i % 2)
          opts.shapes[id + 1].shape = Shape::Box;
        v.push_back(anchor);
        v.push_back(moving);
      }
      Runtime run;
      if (!run.open(c, v) || !run.configure_solver(opts))
        return 1;
      std::vector<double> times;
      for (int f = 1; f <= 320; ++f) {
        auto start = std::chrono::steady_clock::now();
        if (!run.advance(f, 8333334))
          return 2;
        auto end = std::chrono::steady_clock::now();
        if (run.stats().contacts != unsigned(count))
          return 3;
        if (f > 20)
          times.push_back(
              std::chrono::duration<double, std::milli>(end - start).count());
      }
      auto out = run.bodies();
      for (int i = 0; i < count; ++i)
        if (std::abs(out[2 * i + 1].sphere.body.position.y - 1) > .001)
          return 4;
      std::sort(times.begin(), times.end());
      std::cout << k + 1 << ',' << count * 2 << ',' << count << ",300,"
                << times[149] << ',' << times[284] << ',' << times[296] << ','
                << std::count_if(times.begin(), times.end(),
                                 [](double t) { return t > 1000. / 120; })
                << std::endl;
    }
}
