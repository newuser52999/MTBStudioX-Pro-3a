// © 2026 MTBSTUDIOX
#include "contact.hpp"
#include "mixed.hpp"
#include <atomic>
#include <iostream>
#include <random>
#include <thread>
using namespace mtb::physics45;
using namespace mtb::physics45::advanced;
namespace ct = mtb::physics45::advanced::contact;
using BB = ct::Bounds;
#define OK(x)                                                                  \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " line " +                    \
                               std::to_string(__LINE__));                      \
  } while (false)
namespace {
bool isNearValue(double x, double y, double tol = 1e-13) {
  return std::abs(x - y) <= tol;
}
Body ball(Id id, V p = {}, V v = {}, double w = 1, double r = .5) {
  Body b{};
  b.sphere = {id, {p, v, w}, r, {}};
  return b;
}
Collider kind(Shape shape) {
  Collider g;
  g.shape = shape;
  return g;
}
Collider cube(double k = .5) {
  auto g = kind(Shape::Hull);
  for (auto x : {-k, k})
    for (auto y : {-k, k})
      for (auto z : {-k, k})
        g.vertices.push_back({x, y, z});
  return g;
}
Collider floorMesh() {
  return ct::heightfield(2, 2, 4, std::array<double, 4>{0, 0, 0, 0});
}
Collider compound() {
  auto g = kind(Shape::Compound);
  g.parts = {{Shape::Sphere, {-1, 0, 0}}, {Shape::Box, {1, 0, 0}}};
  return g;
}
void turn(Body &b, double a) {
  b.angular.orientation = {std::cos(a / 2), 0, 0, std::sin(a / 2)};
}
ct::Pairs oracle(const std::vector<BB> &v) {
  ct::Pairs out;
  for (size_t i = 0; i < v.size(); ++i)
    for (size_t j = i + 1; j < v.size(); ++j) {
      bool hit = true;
      for (int k = 0; k < 3; k++)
        hit &= std::max(ct::coord(v[i].lo, k), ct::coord(v[j].lo, k)) <=
               std::min(ct::coord(v[i].hi, k), ct::coord(v[j].hi, k));
      if (hit)
        out.emplace_back(i, j);
    }
  return out;
}
std::vector<BB> boxes(unsigned n) {
  std::mt19937 gen(80);
  auto rnd = [&]() { return (int(gen() % 1000) - 500) / 100.; };
  std::vector<BB> a;
  for (unsigned i = 0; i < n; i++) {
    V u{rnd(), rnd(), rnd()};
    a.push_back({u, u + V{1, 1, 1}});
  }
  return a;
}
Scene many() {
  Scene v;
  for (unsigned i = 0; i < 96; i++)
    v.push_back(ball(i + 1, {double(i / 2) * 3. + (i % 2) * .9, 0, 0}));
  return v;
}
bool simulated(const double *lo, const double *hi, unsigned *out,
               unsigned count, unsigned wave) {
  if (wave != 32 && wave != 64)
    return false;
  for (unsigned i = 0; i < count; i++) {
    unsigned j = i + 1;
    while (j < count && interval_le(lo[j], hi[i]))
      j++;
    out[i] = j;
  }
  return true;
}
void run(int n) {
  Runtime r;
  Config c;
  c.gravity = {};
  c.solver.iterations = 10;
  Setup o;
  o.contact.enabled = true;
  Body a = ball(1), b = ball(2, {.9, 0, 0}, {}, 0);
  auto sphere = kind(Shape::Sphere), box = kind(Shape::Box),
       ob = kind(Shape::OrientedBox), caps = kind(Shape::Capsule);
  auto start = [&](Scene v, Kernel k = nullptr) {
    OK(r.open(c, std::move(v), k) && r.configure_solver(o));
  };
  auto go = [&](int i = 1) { OK(r.advance(i, 8333334)); };
  auto diag = [&] { return r.solver_state()->last; };
  auto vel = [&](int i = 0) { return r.bodies().at(i).sphere.body.velocity; };
  auto at = [&](int i = 0) { return pos(r.bodies().at(i)); };
  auto reject = [&]() {
    OK(r.open(c, {a, b}));
    auto s = r.checkpoint();
    OK(!r.configure_solver(o) && s == r.checkpoint());
  };
  auto fast = [&] {
    c.solver.backend = Mode::V3Evolution;
    a = ball(1, {-4, 0, 0}, {1200, 0, 0}, 1, .25);
    b = ball(2, {}, {}, 0);
  };
  auto ground = [&]() {
    o.shapes[2] = floorMesh();
    a = ball(1, {1, .4, 2});
    b = ball(2, {}, {}, 0);
  };
  ct::Tree tree;
  Diagnostics stats{};
  switch (n) {
  case 1:
  case 2:
  case 3: {
    c.solver.backend = Mode(n - 1);
    start({a, b});
    go();
    OK(r.stats().contacts == 1 && r.config().solver.backend == Mode(n - 1));
    break;
  }
  case 4: {
    o.contact.enabled = false;
    start({a, b});
    go();
    auto s = r.checkpoint();
    Runtime v;
    OK(v.recover(s) && v.checkpoint() == s &&
       !v.solver_state()->options.contact.enabled);
    break;
  }
  case 5: {
    o.contact.surfaces[2].mask = 0x80000001u;
    start({b, a});
    go();
    auto s = r.checkpoint();
    Runtime t;
    OK(t.recover(s) && s == t.checkpoint() &&
       t.solver_state()->options.contact.surfaces.at(2).mask == 0x80000001u);
    break;
  }
  case 6: {
    auto q = boxes(135);
    tree.refit(q);
    OK(tree.nodes.size() == 269 && tree.query(q) == oracle(q));
    break;
  }
  case 7: {
    auto q = boxes(79);
    tree.refit(q);
    auto *p = tree.nodes.data();
    q[0] = q[17];
    q[18] = q[17];
    tree.refit(q);
    OK(tree.nodes.data() == p && tree.query(q) == oracle(q));
    break;
  }
  case 8: {
    auto q = boxes(150);
    OK(ct::grid(q, .8, stats) == oracle(q) && stats.gridFallback == 0);
    break;
  }
  case 9: {
    auto q = boxes(40);
    q[2].hi = {300, 300, 300};
    OK(ct::grid(q, 1, stats) == oracle(q) && stats.gridFallback == 1);
    break;
  }
  case 10: {
    std::vector<BB> q{{{-1, -1, -1}, {0, 0, 0}}, {{0, 0, 0}, {1, 1, 1}}};
    tree.refit(q);
    OK(tree.query(q).size() == 1 && ct::grid(q, 1, stats) == oracle(q));
    break;
  }
  case 11: {
    auto z = ct::closest({.25, .25, 3}, {}, {1, 0, 0}, {0, 1, 0});
    OK(norm(z - V{.25, .25, 0}) == 0);
    break;
  }
  case 12: {
    auto z = ct::closest({1, 1, 2}, {}, {1, 0, 0}, {0, 1, 0});
    OK(norm(z - V{.5, .5, 0}) < 1e-13);
    break;
  }
  case 13: {
    auto z = ct::closest({-1, -1, 0}, {}, {1, 0, 0}, {0, 1, 0});
    OK(norm(z) == 0);
    break;
  }
  case 14: {
    ground();
    auto h = collision(a, sphere, b, o.shapes[2]),
         z = collision(b, o.shapes[2], a, sphere);
    OK(h.located && isNearValue(h.depth, .1) && isNearValue(h.normal.y, -1) &&
       norm(z.normal + h.normal) == 0);
    break;
  }
  case 15: {
    b.sphere.body.position.x = 1;
    OK(collision(a, box, b, ob).depth == 0);
    break;
  }
  case 16: {
    auto h = collision(a, cube(), b, cube());
    OK(isNearValue(h.depth, .1, 1e-8) && h.normal.x > .999);
    break;
  }
  case 17: {
    b.sphere.body.position.x = 5;
    OK(!collision(a, cube(), b, ob).depth);
    break;
  }
  case 18: {
    turn(b, .37);
    auto x = collision(a, ob, b, ob), y = collision(a, cube(), b, cube());
    OK(x.depth > 0 && isNearValue(x.depth, y.depth, 1e-8));
    break;
  }
  case 19: {
    auto q = cube();
    for (auto &v : q.vertices)
      v.z = 0;
    o.shapes[1] = q;
    reject();
    break;
  }
  case 20: {
    double d = 1e5;
    b.sphere.body.position.x = .9 * d;
    auto h = collision(a, cube(d / 2), b, cube(d / 2));
    OK(isNearValue(h.depth / d, .1, 1e-9));
    break;
  }
  case 21: {
    fast();
    start({a, b});
    go();
    OK(diag().impacts == 1 && isNearValue(at().x, -.75, 1e-10) &&
       std::abs(vel().x) < 1e-9);
    break;
  }
  case 22: {
    fast();
    o.shapes[2] = box;
    o.shapes[2].half.x = .002;
    start({a, b});
    go();
    OK(diag().continuous && diag().impacts && at().x < -.25);
    break;
  }
  case 23: {
    fast();
    o.shapes[1] = o.shapes[2] = box;
    c.solver.restitution = 1;
    start({a, b});
    go();
    OK(vel().x < -1199 && at().x < -1);
    break;
  }
  case 24: {
    fast();
    o.shapes[2] = floorMesh();
    a = ball(1, {1, 4, 2}, {0, -1200, 0}, 1, .125);
    start({a, b});
    go();
    OK(isNearValue(at().y, .125, 1e-9) && diag().impacts == 1);
    break;
  }
  case 25: {
    fast();
    c.solver.restitution = 1;
    c.solver.budget = 1;
    start({a, b, ball(3, {-6, 0, 0}, {}, 0)});
    auto old = r.checkpoint();
    OK(!r.advance(1, 8333334) && r.checkpoint() == old);
    break;
  }
  case 26: {
    fast();
    o.shapes[2] = ob;
    turn(b, .3);
    start({a, b});
    go();
    OK(diag().impacts && vel().y < 0);
    break;
  }
  case 27: {
    c.solver.backend = Mode::V3Evolution;
    o.shapes[1] = caps;
    a.angular.velocity.z = 120;
    start({a});
    go();
    OK(diag().substeps >= 2 &&
       std::abs(r.bodies()[0].angular.orientation.z) > .3);
    break;
  }
  case 28: {
    c.solver.backend = Mode::V3Evolution;
    o.shapes[1] = compound();
    a.angular.velocity.z = 90;
    start({a});
    go();
    OK(diag().substeps >= 5);
    break;
  }
  case 29: {
    c.solver.backend = Mode::V3Evolution;
    o.shapes[1] = ob;
    o.maxSubsteps = 1;
    a.angular.velocity.z = 150;
    start({a});
    auto snap = r.checkpoint();
    OK(!r.advance(1, 8333334) && snap == r.checkpoint());
    break;
  }
  case 30: {
    fast();
    o.shapes[2] = caps;
    start({a, b});
    go();
    OK(at().x < 0 && diag().continuous && r.stats().contacts == 1);
    break;
  }
  case 31: {
    ground();
    start({a, b});
    go();
    OK(at().y > .48 && r.stats().contacts == 1);
    break;
  }
  case 32: {
    ground();
    a.sphere.body.position.y = .9;
    o.shapes[1] = caps;
    start({a, b});
    go();
    OK(at().y > .98 && r.stats().contacts == 1);
    break;
  }
  case 33: {
    ground();
    o.shapes[1] = box;
    start({a, b});
    go();
    OK(at().y > .47 && r.stats().contacts == 1);
    break;
  }
  case 34: {
    ground();
    auto g = ct::heightfield(2, 2, 2, std::array<double, 4>{0, 1, 0, 1});
    auto h = ct::cast({1, 3, .7}, {0, -4, 0}, 0, b, g);
    OK(h && isNearValue(h->point.y, .5) && h->normal.x < 0);
    break;
  }
  case 35: {
    ground();
    o.shapes[2].vertices[2] = o.shapes[2].vertices[1];
    reject();
    break;
  }
  case 36: {
    o.shapes[1] = compound();
    auto z = bounds(a, o.shapes[1]);
    OK(isNearValue(z.lo.x, -1.5) && isNearValue(z.hi.x, 1.5));
    break;
  }
  case 37: {
    o.shapes[1] = compound();
    b.sphere.body.position = {-1.8, 0, 0};
    start({a, b});
    go();
    OK(at().x > .15);
    break;
  }
  case 38: {
    auto z = compound();
    turn(a, std::acos(-1.) / 2);
    auto q = bounds(a, z);
    OK(isNearValue(q.hi.y, 1.5) && isNearValue(q.lo.x, -.5));
    break;
  }
  case 39: {
    o.shapes[1] = compound();
    o.shapes[2] = floorMesh();
    b.sphere.body.position = {-3, -2, -3};
    start({a, b});
    auto snap = r.checkpoint();
    Runtime t;
    OK(t.recover(snap) && snap == t.checkpoint());
    break;
  }
  case 40: {
    o.shapes[1] = compound();
    o.shapes[1].parts[0].shape = Shape::Compound;
    reject();
    break;
  }
  case 41: {
    o.shapes[1] = o.shapes[2] = ob;
    start({a, b});
    go();
    OK(diag().points == 4 && r.solver_state()->impulses.size() == 4);
    break;
  }
  case 42: {
    o.shapes[1] = o.shapes[2] = ob;
    turn(b, .15);
    start({a, b});
    go();
    OK(diag().points >= 2 && diag().points <= 4);
    break;
  }
  case 43: {
    o.shapes[1] = o.shapes[2] = ob;
    start({a, b});
    go();
    go(2);
    OK(diag().refreshed == 4 && diag().warmPoints == 4);
    break;
  }
  case 44: {
    o.shapes[1] = o.shapes[2] = ob;
    start({a, b});
    go();
    auto s = r.checkpoint();
    Runtime t;
    OK(t.recover(s));
    go(2);
    OK(t.advance(2, 8333334) && r.checkpoint() == t.checkpoint() &&
       t.solver_state()->last.refreshed == 4);
    break;
  }
  case 45: {
    o.contact.correction = .1;
    a.sphere.body.velocity.y = 12;
    start({a, b});
    go();
    go(2);
    OK(diag().points && diag().warmPoints == 0);
    break;
  }
  case 46: {
    o.contact.surfaces[1].friction = .25;
    o.contact.surfaces[2].friction = 1;
    auto z = ct::material(ct::surface(o, 1), ct::surface(o, 2), c);
    OK(z.first == .5);
    break;
  }
  case 47: {
    o.contact.surfaces[1].restitution = .8;
    o.contact.surfaces[2].restitution = .25;
    a.sphere.body.velocity.x = 4;
    start({a, b});
    go();
    OK(isNearValue(vel().x, -3.2));
    break;
  }
  case 48: {
    o.contact.surfaces[1].friction = .25;
    o.contact.surfaces[2].friction = 1;
    a.sphere.body.velocity = {2, 5, 0};
    start({a, b});
    go();
    auto f = r.solver_state()->impulses.begin()->second;
    OK(f.normal > 0 && isNearValue(norm(f.tangent), .5 * f.normal));
    break;
  }
  case 49: {
    fast();
    o.shapes[2] = box;
    c.solver.friction = .5;
    a.sphere.body.velocity.y = 4;
    start({a, b});
    go();
    OK(diag().impacts == 1 && std::abs(vel().y) < 4);
    break;
  }
  case 50: {
    o.contact.surfaces[2].friction = NAN;
    reject();
    break;
  }
  case 51: {
    o.contact.slop = .01;
    o.contact.correction = 1;
    start({a, b});
    go();
    OK(isNearValue(at().x, -.09));
    break;
  }
  case 52: {
    o.contact.passes = 4;
    o.contact.correction = .5;
    start({a, b});
    go();
    OK(isNearValue(at().x, -(.1 - 1e-7) * .9375) && diag().points == 1);
    break;
  }
  case 53: {
    o.contact.passes = 6;
    c.gravity = {0, -9.81, 0};
    Scene v;
    for (int i = 0; i < 4; i++) {
      v.push_back(ball(i + 1, {0, double(i), 0}, {}, i ? 1 : 0));
      o.shapes[i + 1] = box;
    }
    start(v);
    for (int k = 1; k <= 360; k++)
      go(k);
    OK(at(0).y == 0 && std::abs(at(3).y - 3) < .03);
    break;
  }
  case 54: {
    o.contact.correction = 1;
    o.contact.slop = 0;
    start({a, b});
    go();
    OK(norm(vel()) == 0 && isNearValue(at().x, -.1));
    break;
  }
  case 55: {
    o.contact.passes = 9;
    reject();
    break;
  }
  case 56: {
    o.shapes[1] = caps;
    o.shapes[2] = box;
    a.sphere.body.velocity.x = 2;
    start({a, b});
    go();
    OK(diag().points && vel().x < 1e-8);
    break;
  }
  case 57: {
    ground();
    auto z = ct::query({b}, o, {1, 2, 1}, {0, -3, 0}, .3);
    OK(z && isNearValue(z->time, 1.7 / 3) && z->normal.y > .99);
    break;
  }
  case 58: {
    o.shapes[1] = compound();
    o.shapes[2] = box;
    b.sphere.body.position.x = 1.9;
    start({a, b});
    go();
    OK(at().x < 0 && diag().points);
    break;
  }
  case 59: {
    o.shapes[1] = o.shapes[2] = caps;
    o.joints = {{1, 2, JointKind::Distance, .9}};
    b.sphere.body.inverseMass = 1;
    c.solver.backend = Mode::V2Pro;
    start({a, b});
    go();
    OK(diag().rows == 10 && diag().points && diag().islands == 1);
    break;
  }
  case 60: {
    o.shapes[1] = o.shapes[2] = caps;
    o.contact.surfaces[1].mask = 0;
    o.joints = {{1, 2, JointKind::Distance, .9}};
    start({a, b});
    go();
    OK(!r.stats().contacts && diag().rows == 10);
    break;
  }
  case 61: {
    auto t = ct::query({b, a}, o, {-2, 0, 0}, {5, 0, 0});
    OK(t && t->id == 1 && isNearValue(t->time, .3));
    break;
  }
  case 62: {
    turn(a, .5);
    auto t = ct::cast({-2, 0, 0}, {4, 0, 0}, 0, a, ob);
    OK(t && isNearValue(t->time, (2 - .5 / std::cos(.5)) / 4) && t->normal.x < 0);
    break;
  }
  case 63: {
    o.contact.surfaces[1].layer = 2;
    o.contact.surfaces[2].layer = 4;
    auto q = ct::query({a, b}, o, {-2, 0, 0}, {5, 0, 0}, 0, 4);
    OK(q && q->id == 2 &&
       !ct::query({a, b}, o, {-2, 0, 0}, {5, 0, 0}, 0, 4, 2));
    break;
  }
  case 64: {
    o.contact.surfaces[2].trigger = true;
    a.sphere.body.velocity.x = -6;
    start({a, b});
    go();
    OK(diag().entered == 1 && !r.stats().contacts && vel().x == -6);
    go(2);
    OK(diag().exited + diag().stayed == 1);
    go(3);
    OK(r.solver_state()->sensors.empty() && !diag().entered);
    break;
  }
  case 65: {
    fast();
    o.contact.surfaces[2].trigger = true;
    start({a, b});
    go();
    OK(diag().entered && at().x > 5 && !diag().impacts);
    go(2);
    OK(diag().exited == 1);
    break;
  }
  case 66: {
    o.contact.broad = Broad::Tree;
    start(many());
    go();
    OK(r.stats().contacts == 48 && diag().candidates == 48);
    break;
  }
  case 67: {
    o.contact.broad = Broad::Grid;
    o.contact.cell = .75;
    start(many());
    go();
    OK(r.stats().contacts == 48 && diag().candidates == 48);
    break;
  }
  case 68: {
    c.workers = 4;
    start(many());
    go();
    OK(r.stats().parallel && r.stats().contacts == 48);
    break;
  }
  case 69: {
    c.budget_bytes = Runtime::estimate(2) + 2048;
    o.contact.broad = Broad::Grid;
    reject();
    break;
  }
  case 70: {
    c.workers = 2;
    start(many());
    std::atomic<bool> valid = true;
    std::thread reader([&] {
      for (int i = 0; i < 32; i++)
        if (r.bodies().size() != 96)
          valid = false;
    });
    bool ok = true;
    for (int i = 1; i <= 8; i++)
      ok &= r.advance(i, 8333334);
    reader.join();
    OK(valid && ok && r.stats().ticks == 8);
    break;
  }
  case 71:
  case 72: {
    c.wave = n == 71 ? 32 : 64;
    start(many(), simulated);
    go();
    OK(r.stats().accepted && r.stats().contacts == 48 && !r.stats().rejected);
    break;
  }
  case 73: {
    c.wave = 32;
    start(many(), [](const double *, const double *, unsigned *p, unsigned n,
                     unsigned) {
      std::fill_n(p, n, 0u);
      return true;
    });
    go();
    OK(r.stats().rejected && r.stats().contacts == 48);
    break;
  }
  case 74: {
    c.wave = 64;
    c.workers = 3;
    start(many(),
          [](const double *, const double *, unsigned *, unsigned,
             unsigned) -> bool { throw 42; });
    go();
    OK(r.stats().rejected && r.stats().parallel && r.stats().contacts == 48);
    break;
  }
  case 75: {
    c.wave = 32;
    start(many());
    go();
    OK(!r.stats().accepted && r.stats().rejected && r.stats().contacts == 48);
    break;
  }
  case 76: {
    double peak = 0;
    for (int k = 1; k <= 4096; k++) {
      double d = 1. + k / 32.;
      auto t = ct::cast({-d, 0, 0}, {2 * d, 0, 0}, .25, a, sphere);
      OK(t);
      peak = std::max(peak, std::abs(t->time - (d - .75) / (2 * d)));
    }
    std::cout << "4096 axial sphere sweeps max error " << peak << "\n";
    OK(peak <= 1e-13);
    break;
  }
  case 77: {
    o.contact.surfaces[2].trigger = true;
    start({a, b});
    go();
    auto s = r.checkpoint();
    Runtime t;
    OK(t.recover(s));
    go(2);
    OK(t.advance(2, 8333334) && r.checkpoint() == t.checkpoint() &&
       diag().stayed == 1);
    s[s.size() / 2] ^= 1;
    auto orig = r.checkpoint();
    OK(!r.recover(s) && r.checkpoint() == orig);
    break;
  }
  case 78: {
    auto q = boxes(256);
    for (int k = 0; k < 16; k++) {
      tree.refit(q);
      auto ref = oracle(q);
      OK(tree.query(q) == ref && ct::grid(q, 1.25, stats) == ref);
      q[k].lo.y -= .1;
      q[255 - k].hi.z += .1;
    }
    std::cout << "522240 AABB pairs per method\n";
    break;
  }
  case 79: {
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++) {
        c.solver.backend = Mode(i);
        c.assistance = Assistance(j);
        o.contact.broad = Broad(j);
        start({a, b});
        go();
        OK(r.stats().contacts == 1);
        OK(r.close());
      }
    break;
  }
  case 80: {
    ground();
    o.contact.broad = Broad::Tree;
    c.gravity.y = -9.81;
    c.solver.backend = Mode::V3Evolution;
    start({a, b});
    go();
    Runtime t;
    OK(t.recover(r.checkpoint()));
    for (int i = 2; i <= 1200; i++)
      OK(r.advance(i, 8333334) && t.advance(i, 8333334));
    OK(t.checkpoint() == r.checkpoint() && isNearValue(at().y, .5, .001));
    break;
  }
#ifdef MTBX_HIP
  case 81: {
    c.wave = MTBX_WAVE;
    start(many(), hip_ranges);
    go();
    OK(r.stats().accepted && r.stats().contacts == 48 && !r.stats().rejected);
    break;
  }
#endif
  default:
    throw std::invalid_argument("milestone");
  }
}
} // namespace
int main(int argc, char **argv) {
  int failures = 0;
  int id = argc == 2 ? std::stoi(argv[1]) : 0;
  for (int i = id ? id : 1; i <= (id ? id : 80); i++)
    try {
      run(i);
      std::cout << "PASS C" << i << std::endl;
    } catch (const std::exception &e) {
      std::cerr << "FAIL C" << i << " " << e.what() << std::endl;
      ++failures;
    }
  return failures ? 1 : 0;
}
