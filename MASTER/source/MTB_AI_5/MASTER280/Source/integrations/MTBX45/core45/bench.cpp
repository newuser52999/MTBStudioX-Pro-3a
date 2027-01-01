#include "mtbx45.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
using namespace mtb::physics45;
int main() {
  std::cout << "provider,bodies,samples,p50_ms,p95_ms,p99_ms,over_8_333ms\n";
  for (unsigned m = 0; m < 3; ++m)
    for (unsigned n : {128, 1024}) {
      Runtime r;
      Config cfg;
      cfg.solver.backend = Mode(m);
      Scene s(n);
      for (unsigned i = 0; i < n; ++i)
        s[i].sphere = {i + 1, {{5. * i, 1, 0}, {0, 0, 0}, 1}, 1, {}};
      if (!r.open(cfg, std::move(s)))
        return 1;
      std::vector<double> times;
      for (unsigned f = 1; f <= 320; ++f) {
        auto start = std::chrono::steady_clock::now();
        if (!r.advance(f, 8333334))
          return 2;
        auto end = std::chrono::steady_clock::now();
        if (f > 20)
          times.push_back(
              std::chrono::duration<double, std::milli>(end - start).count());
      }
      if (r.stats().ticks != 320 || r.stats().contacts)
        return 3;
      std::sort(times.begin(), times.end());
      std::cout << m + 1 << ',' << n << ',' << times.size() << ',' << times[149]
                << ',' << times[284] << ',' << times[296] << ','
                << std::count_if(times.begin(), times.end(),
                                 [](double t) { return t > 1000. / 120; })
                << '\n';
    }
}
