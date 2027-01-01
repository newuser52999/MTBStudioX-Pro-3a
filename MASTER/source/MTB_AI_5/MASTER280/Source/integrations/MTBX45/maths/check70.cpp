// © 2026 MTBSTUDIOX
#include "ccd.hpp"
#include "gyro.hpp"
#include "mixed.hpp"
#include "monitor.hpp"
#include <iostream>
#include <random>
#include <thread>
#include <type_traits>
using namespace mtb::physics45;
using namespace mtb::physics45::advanced;
using namespace sdkcore::precise;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " line " +                    \
                               std::to_string(__LINE__));                      \
  } while (false)
namespace {
constexpr double h = Runtime::step;
constexpr auto tick_ns = 8333334ull;
using Q = sdkcore::Quaternion;
using T = sdkcore::InverseTensor;
using F = sdkcore::InertiaFactor;
bool eq(double a, double b, double tol = 1e-13) {
  return std::abs(a - b) <= tol;
}
template <class Fn> bool fails(Fn f) {
  try {
    f();
    return false;
  } catch (const std::exception &) {
    return true;
  }
}
Body ball(Id id, double x, double vx = 0, double massInv = 1) {
  Body b{};
  b.sphere = {id, {{x, 0, 0}, {vx, 0, 0}, massInv}, .25, {}};
  return b;
}
bool emulate(const double *lo, const double *hi, unsigned *out, unsigned n,
             unsigned wave) {
  if (wave != 32 && wave != 64)
    return false;
  for (unsigned i = 0; i < n; i++) {
    unsigned j = i + 1;
    while (j < n && interval_le(lo[j], hi[i]))
      ++j;
    out[i] = j;
  }
  return true;
}
Scene line(unsigned n) {
  Scene v;
  for (unsigned i = 0; i < n; i++)
    v.push_back(ball(i + 1, i * 2.));
  return v;
}
Setup chain(unsigned n) {
  Setup o;
  for (unsigned i = 1; i < n; i++)
    o.joints.push_back({i, i + 1, JointKind::Spring, 1, h * h, 0});
  return o;
}
std::optional<double> sweep(double x, double y, double v, double radius = 1) {
  return sdkcore::sphere_toi({x, y, 0}, {-v, 0, 0}, radius * .5, {}, {},
                             radius * .5, 2);
}
void check(int id) {
  Config c;
  c.gravity = {};
  c.solver.iterations = 8;
  Runtime r;
  Setup o;
  auto start = [&](Scene s, Kernel k = nullptr) {
    CHECK(r.open(c, std::move(s), k));
    CHECK(r.configure_solver(o));
  };
  auto once = [&]() { CHECK(r.advance(1, tick_ns) && r.stats().ticks == 1); };
  auto diag = [&]() { return r.solver_state()->last; };
  auto state = [&]() { return measure(r.bodies(), c.solver.backend, o); };
  auto x = [&](unsigned i) { return pos(r.bodies().at(i)).x; };
  auto vx = [&](unsigned i) { return r.bodies().at(i).sphere.body.velocity.x; };
  auto a = ball(1, 0), b = ball(2, 2);
  sdkcore::AngularBody rot{};
  T m{3, 4, 5, .5, -.25, .75};
  const double tiny = 1e-16;
  std::vector<network::Row> rows{{0, 1, {1, 0, 0}, 1, 1},
                                 {1, 2, {1, 0, 0}, 1, 0}};
  std::vector<double> inv{1, 1, 1};
  switch (id) {
  case 1: {
    CHECK((std::is_same_v<V, sdkcore::Vec>));
    CHECK((std::is_same_v<Body, sdkcore::RotatingSphere>));
    CHECK(sizeof(V) == 3 * sizeof(double));
    break;
  }
  case 2: {
    CHECK(r.open(c, {a}));
    auto snap = r.checkpoint();
    CHECK(snap.starts_with("MTBX45-V9"));
    Runtime t;
    CHECK(t.recover(snap) && t.checkpoint() == snap);
    break;
  }
  case 3: {
    o = chain(3);
    start(line(3));
    once();
    auto snap = r.checkpoint();
    Runtime t;
    CHECK(snap.starts_with("MTBX60-V9") && t.recover(snap) &&
          t.checkpoint() == snap);
    break;
  }
  case 4: {
    start({a});
    CHECK(!r.open(c, {b}));
    CHECK(r.bodies().size() == 1 && r.bodies()[0].sphere.id == 1);
    break;
  }
  case 5: {
    start({a});
    for (auto mode : {Mode::V3Evolution, Mode::V2Pro, Mode::V1}) {
      CHECK(r.switch_to(mode));
      CHECK(r.config().solver.backend == mode && r.bodies().size() == 1);
    }
    break;
  }
  case 6: {
    Sum s;
    for (double z : {1e20, 1., -1e20})
      s.add(z);
    CHECK(s.value() == 1);
    break;
  }
  case 7: {
    double u = 0x1p-27;
    Sum s;
    s.product(1 - u, 1 + u);
    s.add(-1);
    CHECK(s.value() == -u * u);
    break;
  }
  case 8: {
    CHECK(sinc(0) == 1 && eq(sinc(.001), .99999983333334167, 2e-16));
    break;
  }
  case 9: {
    CHECK(det2(1 + 0x1p-27, 1, 1, 1 - 0x1p-27) == -0x1p-54);
    break;
  }
  case 10: {
    CHECK(dot3({1., 1., 1.}, {1e24, -1e24, .125}) == .125);
    CHECK(dot3({1., 1., 1.}, {1e24, .125, -1e24}) == .125);
    break;
  }
  case 11: {
    auto n = unit({3e-310, 4e-310, 0});
    CHECK(eq(n.x, .6) && eq(n.y, .8));
    break;
  }
  case 12: {
    auto n = area({3, 4, 5}, {-2, 7, 8});
    CHECK(dot3(n, {3, 4, 5}) == 0 && dot3(n, {-2, 7, 8}) == 0 && n.z == 29);
    break;
  }
  case 13: {
    auto v = F(m).solve(sdkcore::inverse_inertia_world(m, {}, {1, -2, 3}));
    CHECK(norm(v - V{1, -2, 3}) < 1e-13);
    break;
  }
  case 14: {
    auto v = F(T{1e-200, 1, 1e200}).solve({1e-200, 1, 1e200});
    CHECK(norm(v - V{1, 1, 1}) < 1e-13);
    break;
  }
  case 15: {
    CHECK(fails([] { (void)F(T{2, 2, 1, 2}); }) &&
          fails([] { (void)F(T{2, 3, 2, 0, 2}); }) &&
          fails([] { (void)F(T{1, 1, 1, 2}); }) &&
          fails([] { (void)F(T{1, 1, 1, 0, 0, 1}); }));
    break;
  }
  case 16: {
    auto q = sdkcore::normalized_rotation({1e308, 1e308, 1e308, 1e308});
    CHECK(q.w == .5 && q.x == .5 && q.y == .5 && q.z == .5);
    break;
  }
  case 17: {
    rot.velocity = {0, tiny, 0};
    sdkcore::step_angular(rot, {}, h);
    CHECK(eq(rot.orientation.y, tiny * h / 2, 1e-34));
    break;
  }
  case 18: {
    a.angular.orientation = {.7, .1, .3, -.2};
    auto z = rotate(a, rotate(a, {1, 2, 3}), true);
    CHECK(norm(z - V{1, 2, 3}) < 1e-13);
    break;
  }
  case 19: {
    rot.velocity = {.5, 1, 2};
    for (int i = 0; i < 1200; i++)
      sdkcore::step_angular(rot, {}, h);
    auto q = rot.orientation;
    CHECK(eq(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z, 1));
    break;
  }
  case 20: {
    rot.orientation = {0, 0, 0, 0};
    rot.velocity.x = 2;
    CHECK(fails([&] { sdkcore::step_gyro(rot, m, {0, 1, 0}, h); }) &&
          rot.velocity.x == 2 && rot.velocity.y == 0);
    break;
  }
  case 21: {
    a.sphere.body.inverseMass = .25;
    a.sphere.body.velocity = {3, 4, 0};
    auto s = measure({a}, Mode::V1);
    CHECK(s.kinetic == 50 && s.mass == 4 && s.momentum.y == 16);
    break;
  }
  case 22: {
    a.angular.velocity.z = 4;
    a.inertia.zz = 2;
    auto s = measure({a}, Mode::V2Pro);
    CHECK(eq(s.kinetic, 4) && eq(s.angular.z, 2));
    break;
  }
  case 23: {
    a.sphere.body.position.y = 3;
    a.sphere.body.velocity.x = 2;
    b.sphere.body.inverseMass = 0;
    b.sphere.body.velocity.x = 1e9;
    auto s = measure({a, b}, Mode::V1);
    CHECK(s.angular.z == -6 && s.mass == 1 && s.kinetic == 2);
    break;
  }
  case 24: {
    a.inertia = m;
    a.angular.velocity = {1, 2, 3};
    auto initial = measure({a}, Mode::V2Pro);
    sdkcore::step_gyro(a.angular, m, {2, 3, -1}, h);
    auto final = measure({a}, Mode::V2Pro);
    CHECK(norm(final.angular - initial.angular - V{2, 3, -1} * h) < 1e-13);
    break;
  }
  case 25: {
    a.sphere.body.inverseMass = -1;
    CHECK(fails([&] { measure({a}, Mode::V1); }));
    break;
  }
  case 26: {
    a.sphere.force.x = 12;
    start({a});
    once();
    CHECK(eq(vx(0), 12 * h) && eq(x(0), 12 * h * h));
    break;
  }
  case 27: {
    c.gravity.y = -12;
    start({a});
    for (int i = 1; i <= 120; i++)
      CHECK(r.advance(i, tick_ns));
    CHECK(
        eq(r.bodies()[0].sphere.body.position.y, -12 * h * h * 120 * 121 / 2));
    break;
  }
  case 28: {
    c.solver.backend = Mode::V3Evolution;
    o.shapes[1].shape = Shape::Capsule;
    start({ball(1, 0, 60)});
    once();
    CHECK(diag().substeps == 4 && eq(x(0), .5));
    break;
  }
  case 29: {
    c.solver.backend = Mode::V3Evolution;
    o.shapes[1].shape = Shape::Capsule;
    o.maxSubsteps = 3;
    start({ball(1, 0, 60)});
    auto s = r.checkpoint();
    CHECK(!r.advance(1, tick_ns) && s == r.checkpoint());
    break;
  }
  case 30: {
    start({ball(1, 0, 2)});
    CHECK(r.advance(1, 8333333) && r.stats().ticks == 0);
    CHECK(r.advance(2, 1) && eq(x(0), 2 * h));
    break;
  }
  case 31: {
    sdkcore::contact_impulse(a.sphere.body, a.angular, m, {1, 0, 0}, {0, 1, 0});
    CHECK(a.sphere.body.velocity.y == 1 && a.angular.velocity.z == 5 &&
          a.angular.velocity.x == -.25);
    break;
  }
  case 32: {
    c.solver.restitution = 1;
    start({ball(1, 0, 2), ball(2, .5, -2)});
    once();
    CHECK(eq(state().kinetic, 4) && eq(state().momentum.x, 0) && vx(0) < 0);
    break;
  }
  case 33: {
    c.solver.restitution = 0;
    start({ball(1, 0, 3), ball(2, .5, -1)});
    once();
    CHECK(eq(vx(0), 1) && eq(vx(1), 1) && eq(state().kinetic, 1));
    break;
  }
  case 34: {
    o.joints = {{1, 2, JointKind::Distance, 1}};
    start({ball(1, 0, 0, 0), b});
    once();
    CHECK(x(0) == 0 && eq(x(1), 1));
    break;
  }
  case 35: {
    o.joints = {{1, 2, JointKind::Rope, 3}};
    start({a, b});
    once();
    CHECK(eq(x(1), 2) && vx(1) == 0);
    break;
  }
  case 36: {
    o = chain(3);
    start(line(3));
    once();
    CHECK(diag().networkSteps == 1 && !diag().networkFallbacks &&
          eq(x(0), .5) && eq(x(1), 2) && eq(x(2), 3.5));
    break;
  }
  case 37: {
    o = chain(4);
    start(line(4));
    once();
    CHECK(diag().networkSteps == 2 && eq(state().momentum.x, 0) &&
          eq(x(0), 4. / 7));
    break;
  }
  case 38: {
    o = chain(3);
    o.joints[1].kind = JointKind::Rope;
    c.solver.iterations = 24;
    // Compliance stretches the rope. Zero compliance fixes its length.
    for (double alpha : {1., 0.}) {
      o.joints[1].compliance = alpha * h * h;
      start(line(3));
      once();
      CHECK(!diag().networkSteps && !diag().networkFallbacks);
      CHECK(eq(x(2)-x(1),alpha==0?1.:1.5));
      CHECK(r.close());
    }
    break;
  }
  case 39: {
    o = chain(2);
    o.joints[0].damping = 120;
    start({a, b});
    once();
    CHECK(eq(vx(0), 40 * std::exp(-1.)) && eq(state().momentum.x, 0));
    break;
  }
  case 40: {
    o = chain(10);
    c.solver.iterations = 1;
    start(line(10));
    once();
    CHECK(diag().networkFallbacks == 1 && !diag().networkSteps &&
          diag().rows == 9);
    break;
  }
  case 41: {
    CHECK(!sweep(1e10, std::nextafter(1., 2.), 1e10));
    break;
  }
  case 42: {
    auto t = sweep(1e10, 1, 1e10);
    CHECK(t && eq(*t, 1));
    break;
  }
  case 43: {
    auto t = sweep(4e200, 0, 4e200, 1e200);
    CHECK(t && eq(*t, .75));
    break;
  }
  case 44: {
    auto t = sweep(4e-200, 0, 4e-200, 1e-200);
    CHECK(t && eq(*t, .75));
    break;
  }
  case 45: {
    auto t = sweep(std::nextafter(1., 2.), 0, 1);
    CHECK(t && *t == 0x1p-52);
    break;
  }
  case 46: {
    auto y = network::solve(rows, inv, 2);
    CHECK(y && y->iterations == 2 && eq(y->lambda[0], .375) &&
          eq(y->lambda[1], .125));
    break;
  }
  case 47: {
    rows[1].n = {0, 1, 0};
    auto y = network::solve(rows, inv, 1);
    CHECK(y && eq(y->lambda[0], 1. / 3) && y->lambda[1] == 0);
    break;
  }
  case 48: {
    CHECK(!network::solve(rows, inv, 1));
    rows[0].rhs = 0;
    auto y = network::solve(rows, inv, 1);
    CHECK(y && y->iterations == 0 && y->residual == 0);
    break;
  }
  case 49: {
    rows[0].a = 3;
    CHECK(!network::solve(rows, inv, 3));
    rows[0].a = 0;
    inv[0] = -1;
    CHECK(!network::solve(rows, inv, 3));
    inv[0] = 1;
    rows[0].rhs = NAN;
    CHECK(!network::solve(rows, inv, 3));
    break;
  }
  case 50: {
    rows[0].rhs = 1e200;
    auto y = network::solve(rows, inv, 3);
    CHECK(y && eq(y->lambda[0] / 1e200, .375) && y->residual <= 1e187);
    break;
  }
  case 51: {
    Scene v = line(128);
    for (unsigned i = 1; i < 128; i += 2)
      v[i].sphere.body.position.x = 2 * i - 1.6;
    start(v);
    once();
    CHECK(r.stats().contacts == 64 && eq(state().momentum.x, 0));
    break;
  }
  case 52: {
    Scene v = line(97);
    for (unsigned i = 1; i < 97; i++)
      v[i].sphere.body.position.x = .49 * i;
    Runtime t;
    CHECK(t.open(c, v) && t.configure_solver(o));
    c.workers = 4;
    start(v);
    once();
    CHECK(t.advance(1, tick_ns) && r.stats().parallel &&
          t.stats().contacts == r.stats().contacts);
    auto u = t.bodies(), w = r.bodies();
    for (unsigned i = 0; i < w.size(); ++i)
      CHECK(pos(u[i]).x == pos(w[i]).x);
    break;
  }
  case 53: {
    c.budget_bytes = Runtime::estimate(4);
    CHECK(r.open(c, line(4)));
    auto snap = r.checkpoint();
    CHECK(!r.configure_solver(chain(4)) && r.checkpoint() == snap);
    break;
  }
  case 54: {
    std::vector<network::Row> a(4096, rows.front());
    auto y = network::solve(a, inv, 2);
    CHECK(y && y->lambda.size() == 4096 && eq(y->lambda[0], 1. / 8193));
    a.push_back(rows.front());
    CHECK(!network::solve(a, inv, 2));
    break;
  }
  case 55: {
    c.workers = 2;
    start(line(70));
    std::thread worker([&] {
      for (int i = 0; i < 100; i++)
        (void)r.bodies();
    });
    bool ok = true;
    for (int i = 1; i <= 32; i++)
      ok &= r.advance(i, tick_ns);
    worker.join();
    CHECK(ok && r.stats().ticks == 32 && r.stats().parallel > 0);
    break;
  }
  case 56:
  case 57: {
    c.wave = id == 56 ? 32 : 64;
    start({a, ball(2, .49)}, emulate);
    once();
    CHECK(r.stats().accepted == 1 && !r.stats().rejected && diag().points == 1);
    break;
  }
  case 58: {
    CHECK(!interval_le(std::nextafter(1., 2.), 1) &&
          interval_le(1, std::nextafter(1., 2.)));
    CHECK(!interval_le(1e300, 1e299) && interval_le(-1e-310, 0));
    break;
  }
  case 59: {
    std::mt19937_64 g(70);
    for (int i = 0; i < 100000; i++) {
      double x =
          std::ldexp(double(g() % 65536) - 32768., int(g() % 1900) - 950);
      double y =
          i % 2 ? std::nextafter(x, INFINITY) : std::nextafter(x, -INFINITY);
      CHECK(interval_le(x, y) == (x <= y));
    }
    break;
  }
  case 60: {
    c.wave = 64;
    start({a, ball(2, .49)}, [](const double *, const double *, unsigned *end,
                                unsigned n, unsigned) {
      std::fill_n(end, n, 0u);
      return true;
    });
    once();
    CHECK(r.stats().rejected == 1 && r.stats().contacts == 1);
    break;
  }
  case 61:
  case 62:
  case 63: {
    c.assistance = Assistance(id - 61);
    o = chain(3);
    start(line(3));
    once();
    CHECK(tune_network(r, 1, 16) == (id != 61));
    CHECK(r.config().solver.iterations == (id == 61 ? 8u : id == 62 ? 2u : 5u));
    break;
  }
  case 64: {
    c.assistance = Assistance::LocalAI;
    c.solver.iterations = 1;
    o = chain(10);
    start(line(10));
    once();
    CHECK(tune_network(r, 1, 4) && r.config().solver.iterations == 2);
    break;
  }
  case 65: {
    c.assistance = Assistance::Hybrid;
    o = chain(4);
    start(line(4));
    once();
    auto s = r.checkpoint();
    CHECK(!tune_network(r, 10, 1) && s == r.checkpoint());
    CHECK(tune_network(r, 1, 16));
    Runtime t;
    CHECK(t.recover(r.checkpoint()) && t.config().solver.iterations == 5);
    break;
  }
  case 66: {
    double worst = 0;
    for (int k = -800; k <= 800; k++) {
      double z = std::ldexp(1., k);
      auto t = sweep(10 * z, 3 * z, 8 * z, 5 * z);
      CHECK(t);
      worst = std::max(worst, std::abs(*t - .75));
    }
    std::cout << "1601 scaled 3-4-5 sweeps, max absolute error " << worst
              << '\n';
    CHECK(worst <= 1e-13);
    break;
  }
  case 67: {
    std::mt19937 g(12345);
    double peak = 0;
    for (int i = 0; i < 5000; i++) {
      auto rand = [&]() { return (int(g() % 2049) - 1024) / 1024.; };
      T mat{3, 4, 5, rand(), rand(), rand()};
      V v{rand(), rand(), rand()};
      V t{mat.xx * v.x + mat.xy * v.y + mat.xz * v.z,
          mat.xy * v.x + mat.yy * v.y + mat.yz * v.z,
          mat.xz * v.x + mat.yz * v.y + mat.zz * v.z};
      peak = std::max(peak, norm(F(mat).solve(t) - v));
    }
    CHECK(peak <= 1e-13);
    std::cout << "5000 tensor solves, max vector error " << peak << '\n';
    break;
  }
  case 68: {
    double maxerr = 0;
    for (unsigned n = 1; n <= 63; n++) {
      std::vector<network::Row> band;
      for (unsigned i = 0; i < n; i++) {
        double target = double(i + 1) / 64;
        double rhs = 3 * target - (i ? double(i) / 64 : 0) -
                     (i + 1 < n ? double(i + 2) / 64 : 0);
        band.push_back({i, i + 1, {1, 0, 0}, 1, rhs});
      }
      auto y = network::solve(band, std::vector<double>(n + 1, 1.), 64);
      CHECK(y);
      for (size_t i = 0; i < n; i++)
        maxerr = std::max(maxerr, std::abs(y->lambda[i] - (i + 1) / 64.));
    }
    std::cout << "63 spring systems, max absolute error " << maxerr << '\n';
    CHECK(maxerr <= 1e-13);
    break;
  }
  case 69: {
    c.solver.backend = Mode::V2Pro;
    a.angular.velocity = {.2, .5, .8};
    start({a});
    auto initial = state();
    for (int i = 1; i <= 3600; i++)
      CHECK(r.advance(i, tick_ns));
    double drift = std::abs(state().kinetic - initial.kinetic);
    std::cout << "3600 free rotation ticks, energy drift " << drift << '\n';
    CHECK(drift < 1e-10);
    break;
  }
  case 70: {
    for (auto mode : {Mode::V1, Mode::V2Pro, Mode::V3Evolution}) {
      c.solver.backend = mode;
      o = chain(4);
      for (auto &j : o.joints)
        j.damping = 8;
      start(line(4));
      once();
      Runtime t;
      CHECK(t.recover(r.checkpoint()));
      for (int i = 2; i <= 240; i++)
        CHECK(r.advance(i, tick_ns) && t.advance(i, tick_ns));
      CHECK(t.checkpoint() == r.checkpoint() && r.stats().ticks == 240);
      CHECK(r.close());
    }
    break;
  }
#ifdef MTBX_HIP
  case 71: {
    double lo[]{1, std::nextafter(1., 2.), 2}, hi[]{1, 2, 3};
    unsigned out[3]{};
    CHECK(hip_ranges(lo, hi, out, 3, MTBX_WAVE) && out[0] == 1 && out[1] == 3 &&
          out[2] == 3);
    break;
  }
#endif
  default:
    throw std::invalid_argument("unknown test");
  }
}
} // namespace
int main(int argc, char **argv) {
  int i = 0;
  try {
    int v = argc > 1 ? std::stoi(argv[1]) : 0;
    for (i = v ? v : 1; i <= (v ? v : 70); i++) {
      check(i);
      std::cout << "PASS M" << i << std::endl;
    }
  } catch (const std::exception &e) {
    std::cerr << "FAIL M" << i << " " << e.what() << std::endl;
    return 1;
  }
}
