// © 2026 MTBSTUDIOX
#include "ccd.hpp"
#include <iomanip>
#include <iostream>
int main() {
  mtbx::core::Vec p, v;
  double r;
  std::cout << std::setprecision(17);
  while (std::cin >> p.x >> p.y >> p.z >> v.x >> v.y >> v.z >> r) {
    auto t = mtbx::core::sphere_toi(p, v, .5 * r, {}, {}, .5 * r, 2.);
    std::cout << t.value_or(-1.) << '\n';
  }
  return std::cin.eof() ? 0 : 1;
}
