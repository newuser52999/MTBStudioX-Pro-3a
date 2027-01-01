// © 2026 MTBSTUDIOX
// Compile separately with the matching headers and library for each revision.
// Run writers 45, 60, 70 and 80, then reader 90, in the same empty scratch
// directory.
#include "mtbx45.hpp"
#include <fstream>
#include <iostream>
#include <iterator>
using namespace mtb::physics45;
int main() {
  for (int mode = 0; mode < 3; mode++) {
    Runtime r;
    const auto path = [=](int rev) {
      return "sample_" + std::to_string(rev) + "_" + std::to_string(mode) +
             ".bin";
    };
#if REV == 45 || REV == 60 || REV == 70 || REV == 80
    Config c;
    c.gravity = {};
    c.solver.backend = Mode(mode);
    Body a{}, b{};
    a.sphere = {1, {{0, 0, 0}, {.25, 0, 0}, 1}, .25, {}};
    b.sphere = {2, {{2, 0, 0}, {.25, 0, 0}, 1}, .25, {}};
    if (!r.open(c, {a, b}))
      return 1;
#if REV >= 60
    advanced::Setup setup;
    setup.joints.push_back({1, 2, advanced::JointKind::Spring, 2, .0001, 1});
    if (REV == 70)
      setup.shapes[1].shape = advanced::Shape::Capsule;
#if REV == 80
    setup.contact.enabled = true;
    setup.contact.surfaces[1].friction = .3;
#endif
    if (!r.configure_solver(setup))
      return 2;
#endif
    if (!r.advance(1, 8333334))
      return 3;
    auto bytes = r.checkpoint();
    std::ofstream file(path(REV), std::ios::binary);
    if (!file.write(bytes.data(), bytes.size()))
      return 4;
#elif REV == 90
    for (int rev : {45, 60, 70, 80}) {
      std::ifstream f(path(rev), std::ios::binary);
      std::string bytes{std::istreambuf_iterator<char>(f), {}};
      if (bytes.empty() || !r.recover(bytes) || r.checkpoint() != bytes ||
          r.config().solver.backend != Mode(mode) ||
          r.solver_state().has_value() != (rev >= 60))
        return 5;
      if (!r.advance(2, 8333334) || r.stats().ticks != 2 || !r.close())
        return 6;
      std::cout << "V" << rev << " to rigid V90, edition " << mode + 1 << ", "
                << bytes.size() << " bytes, exact round trip and resume PASS\n";
    }
#else
#error Define REV as 45, 60, 70, 80 or 90
#endif
  }
}
