// © 2026 MTBSTUDIOX
#include "dispatch.hpp"
#include "mtbx45.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace mtb::physics45;
#define ENSURE(x)                                                              \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(#x);                                            \
  } while (0)
#ifdef _WIN32
int wmain(int argc, wchar_t **argv)
#else
int main(int argc, char **argv)
#endif
    try {
  ENSURE(argc == 3);
  int n = std::stoi(argv[1]);
  if (n == 79) {
    ENSURE(mtb80::quoted_arg(L"") == L"\"\"");
    ENSURE(mtb80::quoted_arg(L"a b\\") == L"\"a b\\\\\"");
    ENSURE(mtb80::quoted_arg(L"a\"b") == L"\"a\\\"b\"");
    ENSURE(mtb80::command(L"app.exe", {L"one two", L"&"}) ==
           L"\"app.exe\" \"one two\" \"&\" --windows");
    bool tooLong = false;
    try {
      mtb80::command(L"x", {std::wstring(32767, L'Z')});
    } catch (const std::length_error &) {
      tooLong = true;
    }
    ENSURE(tooLong);
    return 0;
  }
  ENSURE(n >= 51 && n <= 60);
  std::ifstream in(std::filesystem::path(argv[2]), std::ios::binary);
  ENSURE(in);
  std::string doc{std::istreambuf_iterator<char>(in), {}};
  ENSURE(doc.starts_with("MTBHYBRID 9"));
  Config cfg;
  cfg.gravity = {};
  cfg.solver.backend = Mode((n - 51) % 3);
  cfg.assistance = n == 60 ? Assistance::Hybrid : Assistance((n - 51) / 3);
  Body a{}, b{};
  a.sphere = {1, {{0, 0, 0}, {.2, 0, 0}, 1}, .5, {}};
  b.sphere = {2, {{.92, 0, 0}, {-.1, 0, 0}, 1}, .5, {}};
  Runtime rt;
  ENSURE(rt.open_v9(doc, cfg, {a, b}) && rt.project_v9() == doc);
  auto legacy = rt.checkpoint();
  advanced::Setup setup;
  if (n >= 54)
    setup.shapes[2].shape = advanced::Shape::Box;
  if (n >= 57) {
    advanced::Joint j;
    j.a = 1;
    j.b = 2;
    j.kind = advanced::JointKind::Spring;
    j.rest = .9;
    j.compliance = .05;
    setup.joints.push_back(j);
  }
  ENSURE(rt.configure_solver(setup));
  if (n == 60) {
    auto before = rt.checkpoint();
    auto invalid = setup;
    invalid.shapes[55].shape = advanced::Shape::Capsule;
    ENSURE(!rt.configure_solver(invalid) && rt.checkpoint() == before);
    ENSURE(rt.recover(legacy) && !rt.solver_state() &&
           rt.configure_solver(setup));
  }
  if (cfg.assistance != Assistance::Native)
    ENSURE(rt.suggest(1, [](auto...) { return Vec{1, 0, 0}; }));
  ENSURE(rt.advance(1, 16666667) && rt.stats().ticks == 2);
  auto snap = rt.checkpoint();
  ENSURE(snap.starts_with("MTBX60-V9"));
  ENSURE(!rt.advance(1, 16666667) && rt.checkpoint() == snap);
  for (unsigned i = 2; i <= 10; ++i)
    ENSURE(rt.advance(i, 16666667));
  auto final = rt.checkpoint();
  ENSURE(rt.stats().ticks == 20 && rt.recover(snap));
  for (unsigned i = 2; i <= 10; ++i)
    ENSURE(rt.advance(i, 16666667));
  ENSURE(rt.checkpoint() == final && rt.project_v9() == doc);
  for (auto &body : rt.bodies())
    ENSURE(sdkcore::finite(body.sphere.body.position));
  std::cout << "PASS backend " << unsigned(cfg.solver.backend) << " assistance "
            << unsigned(cfg.assistance)
            << " 20 ticks V9 parity and exact replay\n";
  return 0;
} catch (const std::exception &ex) {
  std::cerr << ex.what() << '\n';
  return 1;
}
