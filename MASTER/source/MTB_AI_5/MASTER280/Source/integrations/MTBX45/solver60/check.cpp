// © 2026 MTBSTUDIOX
#include "solver.hpp"
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <random>
#include <thread>
using namespace mtb::physics45;
using namespace mtb::physics45::advanced;
#define TEST(x)                                                                \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " line " +                    \
                               std::to_string(__LINE__));                      \
  } while (0)
namespace {
constexpr auto step = 8333334ull;
bool close(double a, double b, double eps = 1e-13) {
  return std::abs(a - b) <= eps;
}
Body ball(Id id, double x = 0, double vx = 0, double w = 1,
          double radius = .5) {
  Body b{};
  b.sphere = {id, {{x, 0, 0}, {vx, 0, 0}, w}, radius, {}};
  return b;
}
Collider box(Shape t = Shape::Box) {
  Collider g;
  g.shape = t;
  return g;
}
Collider hull() {
  auto g = box(Shape::Hull);
  for (auto x : {-.5, .5})
    for (auto y : {-.5, .5})
      for (auto z : {-.5, .5})
        g.vertices.push_back({x, y, z});
  return g;
}
Scene sparse(unsigned n) {
  Scene s;
  for (unsigned i = 0; i < n; ++i)
    s.push_back(ball(i + 1, 3 * i, .25));
  return s;
}
bool mock(const double *lo, const double *hi, unsigned *end, unsigned n,
          unsigned wave) {
  if (wave != 32 && wave != 64)
    return false;
  for (unsigned i = 0; i < n; ++i) {
    auto j = i + 1;
    while (j < n && lo[j] <= hi[i])
      ++j;
    end[i] = j;
  }
  return true;
}
void run(int n) {
  Config c;
  c.gravity = {};
  c.solver.friction = .5;
  c.solver.iterations = 12;
  c.solver.restitution = .75;
  Setup o;
  Runtime r;
  auto a = ball(1), b = ball(2, .91);
  auto start = [&](Scene v, Kernel k = nullptr) {
    TEST(r.open(c, std::move(v), k));
    TEST(r.configure_solver(o));
  };
  auto first = [&]() {
    TEST(r.advance(1, step));
    TEST(r.stats().ticks == 1);
  };
  auto info = [&] { return r.solver_state()->last; };
  auto x = [&](int i = 0) { return r.bodies().at(i).sphere.body.position.x; };
  auto vx = [&](int i = 0) { return r.bodies().at(i).sphere.body.velocity.x; };
  auto pro = [&] { c.solver.backend = Mode::V2Pro; };
  auto evo = [&] { c.solver.backend = Mode::V3Evolution; };
  auto link = [&](JointKind kind) {
    Joint j;
    j.kind = kind;
    j.a = 1;
    j.b = 2;
    j.rest = 2;
    o.joints = {j};
  };
  switch (n) {
  case 1: {
    TEST(r.open(c, {a}));
    auto legacy = r.checkpoint();
    TEST(legacy.starts_with("MTBX45-V9"));
    TEST(r.configure_solver(o) && r.checkpoint().starts_with("MTBX60-V9"));
    TEST(r.recover(legacy) && !r.solver_state());
    TEST(r.checkpoint() == legacy);
    break;
  }
  case 2: {
    start({a, b});
    for (auto m : {Mode::V2Pro, Mode::V3Evolution, Mode::V1}) {
      TEST(r.switch_to(m) && r.config().solver.backend == m);
      TEST(r.solver_state());
    }
    TEST(r.clear_solver() && !r.solver_state());
    break;
  }
  case 3: {
    start({a});
    auto old = r.checkpoint();
    o.shapes[99] = box();
    TEST(!r.configure_solver(o));
    TEST(old == r.checkpoint());
    break;
  }
  case 4: {
    start({a, b});
    TEST(!r.remove_stage(1) && !r.add_stage({3, 3, 0, 0, 0}));
    TEST(r.clear_solver() && r.remove_stage(2));
    break;
  }
  case 5: {
    start({a});
    first();
    auto s = r.checkpoint();
    TEST(!r.advance(1, step) && !r.advance(3, step));
    TEST(r.checkpoint() == s);
    break;
  }
  case 6: {
    c.gravity = {0, -9.81, 0};
    start({a});
    first();
    TEST(close(r.bodies()[0].sphere.body.position.y, -9.81 / 14400));
    break;
  }
  case 7: {
    a = ball(1, 0, 0, 0);
    c.gravity.y = -10;
    start({a});
    TEST(r.advance(1, 250000000) && r.bodies()[0].sphere.body.position.y == 0);
    break;
  }
  case 8: {
    a = ball(1, -.5, 1);
    b = ball(2, .5, -1);
    start({a, b});
    first();
    TEST(close(vx() + vx(1), 0));
    TEST(vx() < 0 && vx(1) > 0);
    break;
  }
  case 9: {
    a = ball(1, 0, 0, .25);
    a.sphere.force = {12, 0, 0};
    start({a});
    first();
    TEST(close(vx(), .025));
    break;
  }
  case 10: {
    a = ball(1, 1e12 - 1.5, 120);
    start({a});
    auto s = r.checkpoint();
    TEST(!r.advance(1, 16666667) && r.checkpoint() == s);
    break;
  }
  case 11: {
    pro();
    a.angular.velocity = {0, 0, 3};
    start({a});
    first();
    TEST(close(r.bodies()[0].angular.orientation.z, std::sin(3. / 240)));
    break;
  }
  case 12: {
    pro();
    a.inertia = {2, 1, 3, .2, .1, .15};
    a.angular.velocity = {1, 2, 3};
    start({a});
    first();
    auto z = r.bodies()[0].angular;
    TEST(z.velocity.x != 1 &&
         close(z.orientation.w * z.orientation.w +
                   sdkcore::dot(
                       {z.orientation.x, z.orientation.y, z.orientation.z},
                       {z.orientation.x, z.orientation.y, z.orientation.z}),
               1));
    break;
  }
  case 13: {
    pro();
    a.sphere.body.velocity = {3, 1, 0};
    start({a, b});
    first();
    TEST(std::abs(r.bodies()[0].angular.velocity.z) > 0);
    break;
  }
  case 14: {
    pro();
    a.angular.velocity = {1, 2, 3};
    start({a});
    for (int i = 1; i <= 50; ++i)
      TEST(r.advance(i, step));
    auto u = r.bodies()[0].angular.velocity;
    TEST(close(sdkcore::dot(u, u), 14, 1e-10));
    break;
  }
  case 15: {
    pro();
    a.inertia.xy = 2;
    TEST(!r.open(c, {a}));
    TEST(!r.active());
    break;
  }
  case 16: {
    evo();
    a = ball(1, -5, 1200);
    b = ball(2, 0, 0, 0);
    start({a, b});
    first();
    TEST(info().continuous && vx() < 0 && x() <= -1);
    break;
  }
  case 17: {
    evo();
    o.shapes[2] = box();
    a = ball(1, -5, 1200);
    b = ball(2, 0, 0, 0);
    start({a, b});
    first();
    TEST(info().continuous && vx() < 0);
    break;
  }
  case 18: {
    evo();
    o.shapes[1] = box(Shape::Capsule);
    a = ball(1, 0, 90);
    start({a});
    first();
    TEST(info().substeps == 3 && close(x(), .75));
    break;
  }
  case 19: {
    evo();
    o.maxSubsteps = 2;
    o.shapes[1] = box(Shape::Capsule);
    start({ball(1, 0, 120)});
    auto old = r.checkpoint();
    TEST(!r.advance(1, step) && old == r.checkpoint());
    TEST(r.velocity(1, 0, 0));
    first();
    break;
  }
  case 20: {
    evo();
    o.shapes[1] = box(Shape::OrientedBox);
    a.angular.velocity.z = 60;
    start({a});
    first();
    TEST(info().substeps > 1 && r.stats().ticks == 1);
    break;
  }
  case 21: {
    link(JointKind::Distance);
    start({a, ball(2, 4)});
    first();
    TEST(close(x(), 1) && close(x(1), 3));
    break;
  }
  case 22: {
    link(JointKind::Spring);
    o.joints[0].compliance = 1. / 14400;
    start({a, ball(2, 5)});
    first();
    TEST(close(x(1) - x(), 3));
    break;
  }
  case 23: {
    link(JointKind::Rope);
    start({a, ball(2, 1.5)});
    first();
    TEST(x() == 0 && x(1) == 1.5);
    break;
  }
  case 24: {
    link(JointKind::Distance);
    start({ball(1, 0, 0, 0), ball(2, 4)});
    first();
    TEST(x() == 0 && close(x(1), 2));
    break;
  }
  case 25: {
    link(JointKind::Spring);
    o.joints[0].damping = 120;
    start({a, ball(2, 4)});
    first();
    TEST(close(vx(), 120 * std::exp(-1.), 1e-12));
    break;
  }
  case 26: {
    auto t = box(Shape::OrientedBox);
    b.angular.orientation = {std::cos(.3), 0, 0, std::sin(.3)};
    b.sphere.body.position.x = 1.1;
    TEST(collision(a, t, b, t).depth > 0);
    b.sphere.body.position.x = 2;
    TEST(collision(a, t, b, t).depth == 0);
    break;
  }
  case 27: {
    auto g = hull();
    b.sphere.body.position.x = 2;
    TEST(collision(a, g, b, g).depth == 0);
    break;
  }
  case 28: {
    auto g = hull();
    auto h = collision(a, g, b, g);
    TEST(close(h.depth, .09, 1e-7) && h.normal.x > .999);
    o.shapes = {{1, g}, {2, g}};
    start({a, b});
    first();
    TEST(info().points == 1 && x(1) - x() > .91);
    break;
  }
  case 29: {
    auto g = hull();
    g.vertices.resize(3);
    o.shapes[1] = g;
    TEST(r.open(c, {a}) && !r.configure_solver(o));
    break;
  }
  case 30: {
    o.shapes = {{1, box(Shape::Capsule)}, {2, box(Shape::OrientedBox)}};
    start({a, b});
    first();
    TEST(r.stats().contacts == 1 && x() < 0);
    break;
  }
  case 31: {
    evo();
    o.shapes = {{1, box()}, {2, box()}};
    a = ball(1, -4, 900);
    b = ball(2, 0, 0, 0);
    start({a, b});
    first();
    TEST(info().continuous && vx() < 0 && x(1) == 0);
    break;
  }
  case 32: {
    o.shapes = {{1, box()}, {2, box()}};
    start({a, b});
    first();
    TEST(info().points == 4 && r.solver_state()->impulses.size() == 4 &&
         r.stats().contacts == 1);
    break;
  }
  case 33: {
    auto g = box(Shape::Capsule);
    TEST(close(collision(a, g, b, g).depth, .09));
    TEST(close(collision(a, g, b, {}).depth, .09));
    break;
  }
  case 34: {
    o.shapes[2] = box(Shape::OrientedBox);
    b.angular.orientation = {.9238795325112867, 0, 0, .3826834323650898};
    start({a, b});
    first();
    TEST(r.stats().contacts == 1 && info().points == 1);
    break;
  }
  case 35: {
    evo();
    c.solver.budget = 1;
    c.solver.restitution = 1;
    start({ball(1, 0, 1800), ball(2, -2, 0, 0), ball(3, 2, 0, 0)});
    auto old = r.checkpoint();
    TEST(!r.advance(1, step) && old == r.checkpoint());
    break;
  }
  case 36: {
    pro();
    a.sphere.body.velocity = {1, 10, 0};
    start({a, b});
    first();
    auto f = r.solver_state()->impulses.begin()->second;
    TEST(f.normal > 0 && sdkcore::dot(f.tangent, f.tangent) <=
                             .25 * f.normal * f.normal + 1e-12);
    break;
  }
  case 37: {
    c.solver.restitution = 1;
    start({ball(1, -.5, 3), ball(2, .5, -3)});
    first();
    TEST(close(vx(), -3) && close(vx(1), 3));
    break;
  }
  case 38: {
    start({a, b});
    first();
    TEST(close(vx(), 0) && close(vx(1), 0));
    TEST(r.advance(2, step) && info().warmPoints > 0);
    r.close();
    c.gravity = {0, -9.81, 0};
    a.sphere.body.position = {0, 1, 0};
    b = ball(2, 0, 0, 0);
    start({a, b});
    first();
    TEST(r.solver_state()->impulses.begin()->second.normal > 0);
    for (int i = 2; i <= 120; ++i) {
      TEST(r.advance(i, step) && info().warmPoints == 1);
      TEST(close(r.bodies()[0].sphere.body.velocity.y, 0));
    }
    auto snap = r.checkpoint();
    TEST(r.recover(snap) && r.checkpoint() == snap);
    break;
  }
  case 39: {
    o.sleepTicks = 3;
    start({a});
    TEST(r.advance(1, 25000000) && info().asleep == 1);
    TEST(r.set_force(1, {3, 0, 0}) && r.advance(2, step) && vx() > 0 &&
         info().asleep == 0);
    break;
  }
  case 40: {
    o.sleepTicks = 2;
    link(JointKind::Distance);
    start({a, ball(2, 2), ball(3, 6)});
    first();
    TEST(info().islands == 2);
    TEST(r.advance(2, step) && info().asleep == 3);
    TEST(r.velocity(1, 0, 2) && r.advance(3, step) && info().asleep == 1);
    break;
  }
  case 41: {
    link(JointKind::Ball);
    o.joints[0].anchorA = {1, 0, 0};
    o.joints[0].anchorB = {-1, 0, 0};
    start({a, ball(2, 4)});
    first();
    TEST(close(x(1) - x(), 2));
    break;
  }
  case 42: {
    pro();
    link(JointKind::Motor);
    o.joints[0].speed = 10;
    o.joints[0].maxTorque = 12;
    start({a, ball(2, 3)});
    first();
    TEST(close(r.bodies()[0].angular.velocity.y, -.1) &&
         close(r.bodies()[1].angular.velocity.y, .1));
    break;
  }
  case 43: {
    link(JointKind::Rope);
    start({a, ball(2, 3)});
    first();
    TEST(close(x(1) - x(), 2));
    break;
  }
  case 44: {
    link(JointKind::Distance);
    auto j = o.joints[0];
    j.a = 2;
    j.b = 3;
    o.joints.push_back(j);
    c.solver.iterations = 32;
    start({a, ball(2, 3), ball(3, 5)});
    first();
    TEST(info().islands == 1 && info().rows == 64 &&
         close(x(2) - x(), 4, 1e-9));
    break;
  }
  case 45: {
    start({a});
    auto old = r.checkpoint();
    link(JointKind::Distance);
    TEST(!r.configure_solver(o));
    o.joints[0].b = 1;
    TEST(!r.configure_solver(o));
    TEST(old == r.checkpoint());
    break;
  }
  case 46: {
    auto v = sparse(96);
    v[1].sphere.body.position.x = .9;
    Runtime q;
    TEST(q.open(c, v) && q.configure_solver(o));
    c.workers = 4;
    start(v);
    first();
    TEST(q.advance(1, step) && r.stats().parallel > 0 &&
         close(x(), q.bodies()[0].sphere.body.position.x));
    break;
  }
  case 47: {
    auto v = sparse(96);
    for (size_t i = 0; i < v.size(); i++)
      v[i].sphere.body.position = {double(i % 8) * .8, double((i / 8) % 4) * 5.,
                                   double(i / 32) * 5.};
    start(v);
    first();
    TEST(r.stats().contacts == 84);
    break;
  }
  case 48:
  case 49: {
    c.wave = n == 48 ? 32 : 64;
    start({a, b}, mock);
    first();
    TEST(r.stats().accepted == 1 && !r.stats().rejected && info().points == 1);
    break;
  }
  case 50: {
    c.wave = 32;
    start({a, b},
          [](const double *, const double *, unsigned *p, unsigned, unsigned) {
            p[0] = 1;
            return true;
          });
    first();
    TEST(r.stats().rejected && r.stats().contacts == 1);
    r.close();
    c.budget_bytes = Runtime::estimate(2);
    TEST(r.open(c, {a, b}) && !r.configure_solver(o));
    break;
  }
  case 51: {
    start({a});
    int calls = 0;
    TEST(!r.suggest(1, [&](auto...) {
      ++calls;
      return V{};
    }));
    TEST(!r.tune_iterations(2, 20, [&](auto...) {
      ++calls;
      return 8u;
    }));
    TEST(!calls);
    break;
  }
  case 52:
  case 53: {
    c.assistance = n == 52 ? Assistance::LocalAI : Assistance::Hybrid;
    start({a});
    TEST(r.suggest(1, [](auto...) { return V{120, 0, 0}; }));
    first();
    TEST(close(vx(), n == 52 ? 1 : .5));
    TEST(r.tune_iterations(2, 20, [](auto...) { return 6u; }));
    TEST(r.config().solver.iterations == (n == 52 ? 6u : 9u));
    auto saved = r.checkpoint();
    TEST(r.recover(saved) && r.checkpoint() == saved);
    break;
  }
  case 54: {
    c.assistance = Assistance::Hybrid;
    start({a});
    auto snap = r.checkpoint();
    TEST(!r.tune_iterations(4, 32, [](auto...) { return 64u; }));
    TEST(!r.suggest(1, [](auto...) { return V{NAN, 0, 0}; }));
    TEST(!r.suggest(1, [](auto...) -> std::optional<V> { throw 1; }));
    TEST(r.checkpoint() == snap);
    break;
  }
  case 55: {
    c.assistance = Assistance::Hybrid;
    start({a});
    TEST(!r.tune_iterations(2, 20, [&](auto...) {
      r.advance(1, step);
      return 6u;
    }));
    TEST(r.config().solver.iterations == 12);
    TEST(!r.suggest(1, [&](auto...) {
      r.clear_solver();
      return V{1, 0, 0};
    }));
    TEST(!r.solver_state() && r.bodies()[0].sphere.force.x == 0);
    break;
  }
  case 56: {
    pro();
    o.shapes[2] = box();
    link(JointKind::Spring);
    o.joints[0].rest = .9;
    o.joints[0].compliance = .05;
    start({a, b});
    first();
    auto snap = r.checkpoint();
    for (unsigned i = 2; i <= 80; ++i)
      TEST(r.advance(i, step));
    auto end = r.checkpoint();
    TEST(r.recover(snap));
    for (unsigned i = 2; i <= 80; ++i)
      TEST(r.advance(i, step));
    TEST(end == r.checkpoint());
    break;
  }
  case 57: {
    o.shapes[1] = hull();
    start({a});
    auto snap = r.checkpoint();
    for (size_t i = 0; i < snap.size(); i++) {
      auto t = snap;
      t[i] ^= 1;
      TEST(!r.recover(t));
      TEST(!r.recover(std::string_view(snap).substr(0, i)));
    }
    TEST(r.checkpoint() == snap);
    break;
  }
  case 58: {
    start({a, b});
    std::atomic<int> ok{0};
    std::vector<std::thread> pool;
    for (int i = 0; i < 12; ++i)
      pool.emplace_back([&] {
        if (r.advance(1, step))
          ++ok;
      });
    for (auto &t : pool)
      t.join();
    TEST(ok == 1 && r.stats().ticks == 1);
    break;
  }
  case 59: {
    for (int k = 0; k < 3; ++k) {
      c.solver.backend = Mode(k);
      start(sparse(12));
      for (int i = 1; i <= 1200; ++i)
        TEST(r.advance(i, step));
      TEST(r.stats().ticks == 1200 && close(x(), 2.5, 1e-10));
      r.close();
    }
    break;
  }
  case 60: {
    unsigned total = 0;
    o.shapes[2] = box(Shape::Capsule);
    for (auto profile : mtb::sim_make::engines)
      for (int i = 0; i < 5; ++i)
        for (int k = 0; k < 3; ++k)
          for (int m = 0; m < 3; ++m) {
            c.project.engine = profile.id;
            c.studio = Studio(i);
            c.solver.backend = Mode(k);
            c.assistance = Assistance(m);
            start({a, b});
            first();
            TEST(r.stats().contacts == 1);
            auto snap = r.checkpoint();
            TEST(r.recover(snap) && r.switch_to(Mode((k + 1) % 3)));
            TEST(r.advance(2, step));
            r.close();
            ++total;
          }
    TEST(total == 270);
    break;
  }
#ifdef MTBX_HIP
  case 61: {
    c.wave = MTBX_WAVE;
    start({a, b}, hip_ranges);
    first();
    TEST(r.stats().accepted == 1 && r.stats().rejected == 0 &&
         info().points == 1);
    break;
  }
#endif
  default:
    throw std::invalid_argument("milestone");
  }
}
} // namespace
int main(int argc, char **argv) {
  int n = argc == 2 ? std::stoi(argv[1]) : 0;
  int failures = 0;
  for (int k = n ? n : 1; k <= (n ? n : 60); ++k)
    try {
      run(k);
      std::cout << "PASS S" << k << "\n";
    } catch (const std::exception &e) {
      std::cerr << "FAIL S" << k << " " << e.what() << "\n";
      ++failures;
    }
  return failures ? 1 : 0;
}
