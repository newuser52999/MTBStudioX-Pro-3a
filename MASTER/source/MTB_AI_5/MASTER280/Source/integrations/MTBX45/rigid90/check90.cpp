// © 2026 MTBSTUDIOX
#include "mixed.hpp"
#include "monitor.hpp"
#include "rigid.hpp"
#include <atomic>
#include <iostream>
#include <numbers>
#include <thread>
using namespace mtb::physics45;
using namespace mtb::physics45::advanced;
using K = Mechanism;
namespace rg = mtb::physics45::advanced::rigid;
#define OK(x)                                                                  \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " at " +                      \
                               std::to_string(__LINE__));                      \
  } while (false)
namespace {
constexpr double dt = Runtime::step, pi = std::numbers::pi;
bool eq(double a, double b, double e = 1.e-13) { return std::abs(a - b) <= e; }
Body ball(Id id, double x, double w = 1) {
  Body b{};
  b.sphere = {id, {{x, 0, 0}, {}, w}, .25, {}};
  return b;
}
void turn(Body &b, V axis, double a) {
  auto u = unit(axis) * std::sin(a / 2);
  b.angular.orientation = {std::cos(a / 2), u.x, u.y, u.z};
}
Scene many() {
  Scene v;
  for (int k = 1; k <= 72; k++)
    v.push_back(ball(k, k * 2.));
  return v;
}
bool host(const double *lo, const double *hi, unsigned *out, unsigned count,
          unsigned wave) {
  if (wave != 32 && wave != 64)
    return false;
  for (unsigned i = 0; i < count; i++) {
    unsigned j = i + 1;
    while (j < count && interval_le(lo[j], hi[i]))
      ++j;
    out[i] = j;
  }
  return true;
}
void run(int n) {
  Runtime r;
  Config c;
  c.gravity = {};
  c.solver.backend = Mode::V2Pro;
  c.solver.iterations = 12;
  Setup o;
  o.dynamics.enabled = true;
  o.contact.enabled = true;
  auto &d = o.dynamics;
  auto a = ball(1, -2, 0), b = ball(2, 0);
  auto &v = b.sphere.body.velocity;
  auto &w = b.angular.velocity;
  auto start = [&](Scene s, Kernel k = nullptr) {
    OK(r.open(c, std::move(s), k));
    OK(r.configure_solver(o));
  };
  auto pair = [&] { start({a, b}); };
  auto go = [&](unsigned frame = 1) { OK(r.advance(frame, 8333334)); };
  auto step = [&] {
    pair();
    go();
  };
  auto body = [&](int i = 1) { return r.bodies().at(i); };
  auto vel = [&] { return body().sphere.body.velocity; };
  auto omega = [&] { return body().angular.velocity; };
  auto info = [&] { return r.solver_state()->last; };
  auto link = [&](K k) -> Link & {
    Link j;
    j.kind = k;
    j.a = 1;
    j.b = 2;
    j.anchorA = {2, 0, 0};
    d.links.push_back(j);
    return d.links.back();
  };
  auto freeX = [&](double lo, double hi) {
    auto &j = link(K::SixAxis);
    j.linearLow.x = lo;
    j.linearHigh.x = hi;
  };
  auto scalar = [&](double value) { return std::abs(value) < 1e-12; };
  auto invariants = [&] { return measure(r.bodies(), c.solver.backend, o); };
  Collider sphere, box, cap, parts;
  box.shape = Shape::Box;
  cap.shape = Shape::Capsule;
  parts.shape = Shape::Compound;
  parts.parts = {{Shape::Box, {-1, 0, 0}}, {Shape::Box, {1, 0, 0}}};
  switch (n) {
  case 1:
  case 2:
  case 3: {
    c.solver.backend = Mode(n - 1);
    w.y = 1;
    v.x = 1;
    step();
    OK(eq(pos(body()).x, dt) && r.config().solver.backend == Mode(n - 1));
    OK((body().angular.orientation.y == 0) == (n == 1));
    break;
  }
  case 4: {
    d.enabled = false;
    pair();
    auto s = r.checkpoint();
    Runtime t;
    OK(t.recover(s) && !t.solver_state()->options.dynamics.enabled &&
       t.checkpoint() == s);
    break;
  }
  case 5: {
    link(K::Fixed);
    d.fields[2].drag = .1;
    d.midpoint = true;
    step();
    Runtime t;
    auto s = r.checkpoint();
    OK(t.recover(s) && t.checkpoint() == s &&
       t.solver_state()->options.dynamics.midpoint);
    break;
  }
  case 6: {
    auto m = rg::properties(sphere, 1, 3 / (4 * pi));
    OK(eq(m.kg, 1) && eq(m.inverse.yy, 2.5));
    break;
  }
  case 7: {
    box.half = {1, 2, 3};
    auto m = rg::properties(box, 0, 2);
    OK(m.kg == 96 && eq(m.inverse.xx, 1. / 416) && eq(m.inverse.zz, 1. / 160));
    break;
  }
  case 8: {
    cap.segment = 1;
    auto m = rg::properties(cap, 1, 1);
    OK(eq(m.kg, 10 * pi / 3) && eq(m.inverse.yy, 15 / (23 * pi)));
    break;
  }
  case 9: {
    parts.parts[1].offset.x = 3;
    auto m = rg::properties(parts, 0, 1);
    OK(eq(m.centre.x, 1) && eq(m.kg, 2));
    break;
  }
  case 10: {
    parts.parts[1].offset.x = 3;
    w.z = 2;
    turn(b, {0, 0, 1}, pi / 2);
    rg::assign(b, parts, 1);
    OK(eq(pos(b).y, 1) && eq(v.x, -2) && eq(parts.parts[0].offset.x, -2) &&
       eq(b.sphere.body.inverseMass, .5));
    break;
  }
  case 11: {
    auto m = rg::properties(parts, 0, 1);
    OK(eq(m.inverse.xx, 3) && eq(m.inverse.zz, 3. / 7));
    break;
  }
  case 12: {
    parts.parts[0].offset.y = -1;
    parts.parts[1].offset.y = 1;
    auto m = rg::properties(parts, 0, 1);
    auto q = sdkcore::InertiaFactor(m.inverse).solve({1, 0, 0});
    OK(eq(q.x, 7. / 3) && eq(q.y, -2));
    break;
  }
  case 13: {
    turn(b, {0, 0, 1}, pi / 2);
    b.inertia = {1, 2, 3};
    pair();
    OK(r.impulse(2, {0, 1, 0}, {0, 0, 1}) && eq(omega().x, -2));
    break;
  }
  case 14: {
    bool caught = false;
    try {
      rg::assign(b, sphere, -1);
    } catch (const std::invalid_argument &) {
      caught = true;
    }
    OK(caught && b.sphere.body.inverseMass == 1);
    break;
  }
  case 15: {
    d.midpoint = true;
    b.inertia = {1, 2, 3};
    w = {1, 2, 3};
    pair();
    auto h = invariants();
    for (int i = 1; i <= 120; i++)
      go(i);
    OK(norm(invariants().angular - h.angular) < 1.e-11);
    break;
  }
  case 16: {
    v = {1, 2, 3};
    step();
    OK(norm(pos(body()) - V{dt, 2 * dt, 3 * dt}) < 1.e-13);
    break;
  }
  case 17: {
    w.z = 2;
    step();
    OK(eq(body().angular.orientation.z, std::sin(dt)));
    break;
  }
  case 18: {
    o.shapes[2] = box;
    pair();
    OK(r.impulse(2, {0, 1, 0}, {1, 0, 0}) && omega().z == 0 && vel().y == 1);
    break;
  }
  case 19: {
    pair();
    auto snap = r.checkpoint();
    OK(!r.impulse(1, {1, 0, 0}) && snap == r.checkpoint());
    break;
  }
  case 20: {
    a.sphere.body.inverseMass = 1;
    v.x = 2;
    auto &j = link(K::Socket);
    j.anchorA = {1, 0, 0};
    j.anchorB = {-1, 0, 0};
    step();
    OK(eq(vel().x, 1) && eq(body(0).sphere.body.velocity.x, 1));
    break;
  }
  case 21: {
    pair();
    OK(r.impulse(2, {0, 2, 0}, {3, 0, 0}) && omega().z == 6 && vel().y == 2);
    break;
  }
  case 22: {
    d.fields[2].torque.z = 12;
    step();
    OK(eq(omega().z, .1) && norm(vel()) == 0);
    break;
  }
  case 23: {
    auto &f = d.fields[2];
    f.force = {0, 120, 0};
    f.point = {2, 0, 0};
    step();
    OK(eq(vel().y, 1) && eq(omega().z, 2));
    break;
  }
  case 24: {
    pair();
    auto snap = r.checkpoint();
    OK(!r.impulse(2, {NAN, 0, 0}) && !r.impulse(3, {1, 0, 0}) &&
       snap == r.checkpoint());
    break;
  }
  case 25: {
    a.sphere.body.inverseMass = .5;
    pair();
    OK(r.impulse(1, {0, 3, 0}, {1, 0, 0}) &&
       r.impulse(2, {0, -3, 0}, {-1, 0, 0}));
    auto h = invariants();
    OK(norm(h.momentum) == 0 && norm(h.angular) < 1.e-13);
    break;
  }
  case 26: {
    d.midpoint = true;
    w.y = pi;
    pair();
    for (int i = 1; i <= 120; i++)
      go(i);
    OK(eq(body().angular.orientation.y, 1) &&
       scalar(body().angular.orientation.w));
    break;
  }
  case 27: {
    w = {.2, .4, .5};
    b.inertia = {1, 2, 3};
    auto q = b;
    double e = measure({b}, Mode::V2Pro).kinetic;
    for (int i = 0; i < 240; i++) {
      rg::drift(q, dt, false);
      rg::drift(b, dt, true);
    }
    double coarse = std::abs(measure({q}, Mode::V2Pro).kinetic - e),
           fine = std::abs(measure({b}, Mode::V2Pro).kinetic - e);
    std::cout << "240 tick kinetic drift, baseline " << coarse << ", midpoint "
              << fine << std::endl;
    OK(fine < coarse * .1);
    break;
  }
  case 28: {
    c.gravity.y = -12;
    step();
    OK(eq(vel().y, -.1) && eq(pos(body()).y, -.1 * dt));
    break;
  }
  case 29: {
    d.fields[2].drag = 120;
    v.x = 2;
    step();
    OK(eq(vel().x, 2 * std::exp(-1.)));
    break;
  }
  case 30: {
    d.fields[2].angularDrag = 120;
    w.z = 3;
    step();
    OK(eq(omega().z, 3 * std::exp(-1.)));
    break;
  }
  case 31: {
    link(K::Fixed);
    v = {1, 2, 3};
    w = {1, 2, 3};
    step();
    OK(norm(vel()) < 1e-13 && norm(omega()) < 1e-13 && info().rigidRows == 6);
    break;
  }
  case 32: {
    link(K::Hinge);
    w = {1, 2, 3};
    step();
    OK(eq(omega().x, 1) && scalar(omega().y) && scalar(omega().z));
    break;
  }
  case 33: {
    link(K::Slider);
    v = {1, 2, 3};
    w.y = 1;
    step();
    OK(eq(vel().x, 1) && scalar(vel().y) && scalar(vel().z) &&
       scalar(omega().y));
    break;
  }
  case 34: {
    link(K::Socket);
    v.y = 3;
    w.z = 2;
    step();
    OK(scalar(vel().y) && eq(omega().z, 2));
    break;
  }
  case 35: {
    link(K::Fixed);
    turn(b, {0, 0, 1}, .25);
    step();
    OK(eq(omega().z, -.25 * d.bias / dt));
    break;
  }
  case 36: {
    freeX(-1, 1);
    v = {3, 2, 1};
    step();
    OK(eq(vel().x, 3) && scalar(vel().y) && scalar(vel().z));
    break;
  }
  case 37: {
    auto &j = link(K::SixAxis);
    j.angularLow.y = -1;
    j.angularHigh.y = 1;
    w = {1, 2, 3};
    step();
    OK(eq(omega().y, 2) && scalar(omega().x) && scalar(omega().z));
    break;
  }
  case 38: {
    freeX(-1, .005);
    v.x = 3;
    step();
    OK(eq(pos(body()).x, .005));
    break;
  }
  case 39: {
    freeX(-.005, 1);
    v.x = -3;
    step();
    OK(eq(pos(body()).x, -.005));
    break;
  }
  case 40: {
    turn(a, {0, 0, 1}, pi / 2);
    turn(b, {0, 0, 1}, pi / 2);
    freeX(-1, 1);
    d.links[0].anchorA = {0, -2, 0};
    v = {3, 2, 1};
    step();
    OK(eq(vel().y, 2, 1e-11) && scalar(vel().x));
    break;
  }
  case 41: {
    auto &j = link(K::Suspension);
    j.axis = {0, 1, 0};
    j.stiffness = 1200;
    j.damping = 40;
    c.gravity.y = -10;
    pair();
    for (int i = 1; i <= 180; i++)
      go(i);
    OK(std::abs(pos(body()).y + 10. / 1200) < 1e-8);
    break;
  }
  case 42: {
    auto &j = link(K::Suspension);
    j.stiffness = 14400;
    j.rest = .5;
    step();
    OK(eq(pos(body()).x, .25));
    break;
  }
  case 43: {
    link(K::Suspension).damping = 120;
    v.x = 3;
    step();
    OK(eq(vel().x, 1.5));
    break;
  }
  case 44: {
    auto &j = link(K::Suspension);
    j.lower = -.01;
    j.upper = .01;
    v.x = 4;
    step();
    OK(eq(pos(body()).x, .01));
    break;
  }
  case 45: {
    o.joints = {{1, 2, JointKind::Spring, 1, dt * dt, 0}};
    step();
    OK(eq(pos(body()).x, -.5) && info().rows == 12);
    break;
  }
  case 46:
  case 47: {
    a.sphere.body.inverseMass = 1;
    a.angular.velocity.x = 5;
    auto &j = link(K::Gear);
    j.ratio = n == 46 ? 2 : -2;
    step();
    OK(eq(body(0).angular.velocity.x, 4) && eq(omega().x, n == 46 ? -2 : 2));
    break;
  }
  case 48: {
    a.sphere.body.inverseMass = 1;
    auto &j = link(K::Pulley);
    j.anchorA = {};
    j.guideA = {-2, 1, 0};
    j.guideB = {0, 1, 0};
    j.rest = 2;
    v.y = -2;
    step();
    OK(eq(vel().y, -1) && eq(body(0).sphere.body.velocity.y, 1));
    break;
  }
  case 49: {
    auto &j = link(K::Hinge);
    j.speed = 20;
    j.drive = 120;
    step();
    OK(eq(omega().x, 1) && eq(info().peakTorque, 120));
    break;
  }
  case 50: {
    auto &j = link(K::Slider);
    j.speed = -1;
    j.drive = 240;
    step();
    OK(eq(vel().x, -1));
    break;
  }
  case 51: {
    link(K::Socket);
    auto &j = link(K::Socket);
    j.a = 2;
    j.b = 3;
    v.x = 2;
    d.iterations = 48;
    start({a, b, ball(3, 2)});
    go();
    OK(info().islands == 1 && std::abs(vel().x) < 1e-11);
    break;
  }
  case 52: {
    auto &j = link(K::Socket);
    j.anchorA.x = 3;
    j.anchorB.x = 1;
    v.y = 2;
    step();
    OK(eq(vel().y, 1) && eq(omega().z, -1));
    break;
  }
  case 53: {
    link(K::Socket);
    start({a, b, ball(3, 3)});
    go();
    OK(info().islands == 2);
    break;
  }
  case 54: {
    turn(b, {1, 0, 0}, .5);
    auto &j = link(K::Fixed);
    j.reference = b.angular.orientation;
    step();
    OK(scalar(norm(omega())));
    break;
  }
  case 55: {
    c.solver.backend = Mode::V3Evolution;
    link(K::Slider);
    v.x = 60;
    step();
    OK(info().substeps == 4 && info().rigidRows >= 24 && eq(pos(body()).x, .5));
    break;
  }
  case 56: {
    auto &j = link(K::ConeTwist);
    j.cone = .25;
    turn(b, {0, 1, 0}, .5);
    step();
    OK(nearbyint(omega().y) == -7 && eq(omega().y, -.25 * d.bias / dt, 1e-11));
    break;
  }
  case 57: {
    auto &j = link(K::ConeTwist);
    j.lower = -.25;
    j.upper = .25;
    turn(b, {1, 0, 0}, .5);
    step();
    OK(eq(omega().x, -.25 * d.bias / dt, 1e-11));
    break;
  }
  case 58: {
    link(K::ConeTwist).cone = .5;
    turn(b, {0, 0, 1}, .1);
    w.z = 2;
    step();
    OK(eq(omega().z, 2));
    break;
  }
  case 59: {
    auto &j = link(K::Hinge);
    j.lower = 0;
    j.upper = 2.1;
    w.x = -3;
    step();
    OK(eq(omega().x, 0));
    break;
  }
  case 60: {
    auto &j = link(K::Socket);
    j.breakForce = 1000;
    v.x = 3;
    step();
    OK(eq(info().peakForce, 360) && !rg::broken(*r.solver_state(), 0));
    break;
  }
  case 61: {
    link(K::Socket).breakForce = 50;
    v.y = 1;
    step();
    OK(info().fractures == 1 && rg::broken(*r.solver_state(), 0));
    OK(r.impulse(2, {1, 0, 0}));
    go(2);
    OK(eq(vel().x, 1) && info().rigidRows == 0);
    break;
  }
  case 62: {
    link(K::Fixed).breakTorque = 50;
    w.x = 2;
    step();
    OK(eq(info().peakTorque, 240) && info().fractures == 1);
    break;
  }
  case 63: {
    auto &j = link(K::Socket);
    j.breakForce = 120;
    j.fatigueRate = 120;
    j.yieldFraction = .25;
    b.sphere.force.x = 90;
    step();
    OK(eq(r.solver_state()->damage.at(0), 2. / 3));
    go(2);
    OK(info().fractures == 1);
    break;
  }
  case 64: {
    link(K::Fixed).breakForce = 1;
    v.x = 2;
    step();
    auto s = r.checkpoint();
    Runtime t;
    OK(t.recover(s) && s == t.checkpoint() && rg::broken(*t.solver_state(), 0));
    break;
  }
  case 65: {
    link(K::Socket).breakForce = 121;
    v.x = 1;
    step();
    OK(r.solver_state()->damage.empty() && !info().fractures);
    break;
  }
  case 66: {
    o.sleepTicks = 2;
    link(K::Socket);
    step();
    go(2);
    OK(info().asleep == 1);
    break;
  }
  case 67: {
    o.sleepTicks = 1;
    step();
    OK(info().asleep);
    OK(r.impulse(2, {2, 0, 0}));
    go(2);
    OK(!info().asleep && eq(vel().x, 2));
    break;
  }
  case 68: {
    o.shapes[1].shape = o.shapes[2].shape = Shape::Box;
    a.sphere.body.position = {0, -1, 0};
    c.gravity.y = -10;
    pair();
    for (int i = 1; i <= 120; i++)
      go(i);
    OK(std::abs(pos(body()).y) < .001 && r.stats().contacts == 1);
    break;
  }
  case 69: {
    a.sphere.body.inverseMass = 1;
    link(K::Fixed).breakForce = 1;
    v.x = 2;
    step();
    OK(info().fractures == 1 && info().islands == 2);
    break;
  }
  case 70: {
    link(K::Socket);
    c.budget_bytes = Runtime::estimate(2) + 3000;
    OK(r.open(c, {a, b}));
    auto old = r.checkpoint();
    OK(!r.configure_solver(o) && old == r.checkpoint());
    break;
  }
  case 71: {
    c.gravity.y = -10;
    auto &f = d.fields[2];
    f.fluidDensity = 1000;
    f.submergedVolume = .001;
    step();
    OK(scalar(vel().y));
    break;
  }
  case 72: {
    d.fields[2].flow.x = 2;
    d.fields[2].drag = 120;
    step();
    OK(eq(vel().x, 2 * (1 - std::exp(-1.))));
    break;
  }
  case 73: {
    c.gravity.y = -12;
    auto &f = d.fields[2];
    f.fluidDensity = 1;
    f.submergedVolume = 1;
    f.buoyancyCenter.x = 1;
    step();
    OK(eq(omega().z, .1) && eq(vel().y, 0));
    break;
  }
  case 74: {
    o.shapes[2] = cap;
    auto &j = link(K::ConeTwist);
    j.cone = .2;
    turn(b, {0, 0, 1}, .3);
    step();
    OK(omega().z < 0 && info().rigidRows > 3);
    break;
  }
  case 75: {
    auto &j = link(K::Hinge);
    j.axis = {0, 0, 1};
    j.drive = 12;
    j.speed = 10;
    step();
    OK(eq(omega().z, .1) && eq(omega().x, 0));
    break;
  }
  case 76:
  case 77:
  case 78: {
    auto s = many();
    link(K::Socket);
    c.workers = 4;
    o.contact.broad = Broad(n - 76);
    start(s);
    go();
    OK(info().rigidRows == 3 && !r.stats().contacts && info().islands == 71);
    if (n == 76)
      OK(r.stats().parallel > 0);
    break;
  }
  case 79: {
    pair();
    std::atomic<bool> good = true;
    std::thread t([&] {
      for (int i = 0; i < 64; i++)
        if (!r.impulse(2, {1, 0, 0}))
          good = false;
    });
    for (int i = 0; i < 64; i++)
      if (r.bodies().size() != 2)
        good = false;
    t.join();
    OK(good && vel().x == 64);
    break;
  }
  case 80: {
    link(K::Socket);
    d.links.resize(2049, d.links[0]);
    OK(r.open(c, {a, b}) && !r.configure_solver(o));
    d.links.resize(1);
    d.links[0].axis = {};
    OK(!r.configure_solver(o));
    break;
  }
  case 81:
  case 82: {
    c.wave = n == 81 ? 32 : 64;
    link(K::Hinge);
    start(many(), host);
    go();
    OK(r.stats().accepted && info().rigidRows > 0);
    break;
  }
  case 83:
  case 84:
  case 85: {
    c.assistance = Assistance(n - 83);
    link(K::Fixed);
    step();
    OK(rg::tune(r, 2, 20) == (n != 83));
    OK(r.config().solver.iterations == (n == 83 ? 12u : n == 84 ? 3u : 8u));
    break;
  }
  case 86: {
    double peak = 0;
    for (int i = 1; i <= 4096; i++) {
      double radius = .5 + i / 1024.;
      auto m = rg::properties(sphere, radius, 1);
      long double r = radius;
      long double ref =
          15 / (8 * std::numbers::pi_v<long double> * r * r * r * r * r);
      peak = std::max(peak, double(std::abs(m.inverse.xx - ref) / ref));
    }
    std::cout << "4096 solid spheres, peak relative error " << peak
              << std::endl;
    OK(peak <= 1e-13);
    break;
  }
  case 87: {
    c.solver.backend = Mode::V3Evolution;
    link(K::Fixed);
    o.maxSubsteps = 1;
    v.x = 240;
    pair();
    auto s = r.checkpoint();
    OK(!r.advance(1, 8333334) && r.checkpoint() == s);
    s[s.size() / 2] ^= 2;
    auto before = r.checkpoint();
    OK(!r.recover(s) && before == r.checkpoint());
    break;
  }
  case 88: {
    link(K::Hinge).drive = 10;
    d.links[0].speed = 2;
    d.midpoint = true;
    step();
    Runtime t;
    OK(t.recover(r.checkpoint()));
    for (int i = 2; i <= 240; i++) {
      go(i);
      OK(t.advance(i, 8333334));
    }
    OK(t.checkpoint() == r.checkpoint());
    break;
  }
  case 89: {
    auto s = many();
    for (unsigned i = 1; i < s.size(); i++) {
      auto &j = link(K::Socket);
      j.a = i;
      j.b = i + 1;
    }
    s.front().sphere.body.velocity.x = 1;
    start(s);
    for (int i = 1; i <= 240; i++)
      go(i);
    OK(info().islands == 1 && eq(invariants().momentum.x, 1, 1e-10) &&
       std::isfinite(invariants().kinetic));
    break;
  }
  case 90: {
    link(K::Socket);
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++)
        for (int k = 0; k < 5; k++) {
          c.solver.backend = Mode(i);
          c.assistance = Assistance(j);
          c.studio = Studio(k);
          step();
          OK(info().rigidRows == 3 && r.close());
        }
    break;
  }
#ifdef MTBX_HIP
  case 91: {
    c.wave = MTBX_WAVE;
    link(K::Fixed);
    start(many(), hip_ranges);
    go();
    OK(r.stats().accepted && !r.stats().rejected && info().rigidRows);
    break;
  }
#endif
  default:
    throw std::invalid_argument("unknown rigid test");
  }
}
} // namespace
int main(int argc, char **argv) {
  int n = argc == 2 ? std::stoi(argv[1]) : 0, errors = 0;
  for (int i = n ? n : 1; i <= (n ? n : 90); i++)
    try {
      run(i);
      std::cout << "PASS R" << i << std::endl;
    } catch (const std::exception &e) {
      std::cerr << "FAIL R" << i << " " << e.what() << std::endl;
      errors++;
    }
  return errors ? 1 : 0;
}
