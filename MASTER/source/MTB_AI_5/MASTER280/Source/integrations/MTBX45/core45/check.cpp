// © 2026 MTBSTUDIOX
#include "hybrid_input_router.hpp"
#include "mtbx45.hpp"
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <random>
using namespace mtb::physics45;
#define CHECK(e)                                                               \
  do {                                                                         \
    if (!(e))                                                                  \
      throw std::runtime_error(std::string(#e) + " at line " +                 \
                               std::to_string(__LINE__));                      \
  } while (0)
using U = std::uint64_t;
static Body body(U id, double x = 0, double vx = 0) {
  Body b{};
  b.sphere = {id, {{x, 0, 0}, {vx, 0, 0}, 1}, 1, {}};
  return b;
}
static Scene spaced(unsigned n) {
  Scene s;
  for (unsigned i = 0; i < n; ++i)
    s.push_back(body(i + 1, i * 5.0, double(i % 3)));
  return s;
}
static bool reference(const double *x, const double *y, unsigned *ends,
                      unsigned n, unsigned w) {
  if (w != 32 && w != 64)
    return false;
  for (unsigned i = 0; i < n; ++i) {
    unsigned j = i + 1;
    while (j < n && x[j] <= y[i])
      ++j;
    ends[i] = j;
  }
  return true;
}
static bool missing(const double *, const double *, unsigned *e, unsigned n,
                    unsigned) {
  for (unsigned i = 0; i < n; ++i)
    e[i] = i + 1;
  return true;
}
static bool fault(const double *, const double *, unsigned *, unsigned,
                  unsigned) {
  throw 1;
}
static void same(const Scene &a, const Scene &b) {
  CHECK(a.size() == b.size());
  for (size_t i = 0; i < a.size(); ++i) {
    auto &x = a[i].sphere;
    auto &y = b[i].sphere;
    CHECK(x.id == y.id);
    CHECK(x.body.position.x == y.body.position.x &&
          x.body.position.y == y.body.position.y &&
          x.body.position.z == y.body.position.z);
    CHECK(x.body.velocity.x == y.body.velocity.x &&
          x.body.velocity.y == y.body.velocity.y &&
          x.body.velocity.z == y.body.velocity.z);
    CHECK(a[i].angular.orientation.w == b[i].angular.orientation.w &&
          a[i].angular.velocity.z == b[i].angular.velocity.z);
  }
}
static constexpr U tick = 8333334;
static void check(int n) {
  Config c;
  c.gravity = {};
  Runtime r;
  auto a = body(1, 0, 3), b = body(2, 1.9, -1);
  c.solver.restitution = 1;
  c.solver.friction = .6;
  auto hit = [&] {
    CHECK(r.open(c, {a, b}));
    CHECK(r.advance(1, tick));
    CHECK(r.stats().contacts == 1);
  };
  switch (n) {
  case 1: {
    CHECK(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
    CHECK(r.open(c, {a}));
    CHECK(r.project_v9().find("MTBHYBRID 9\n") == 0);
    break;
  }
  case 2: {
    for (unsigned k = 0; k < 3; ++k) {
      c.solver.backend = Mode(k);
      auto s = Scene{a, b};
      sdkcore::ContactCache cache;
      sdkcore::step_backend(s, cache, c.gravity, Runtime::step, c.solver);
      hit();
      same(s, r.bodies());
      r.close();
    }
    break;
  }
  case 3: {
    CHECK(!r.open(c, {a, a}));
    CHECK(!r.open(c, {body(0)}));
    CHECK(!r.active());
    break;
  }
  case 4: {
    a.sphere.radius = -1;
    CHECK(!r.open(c, {a}));
    b.inertia.xx = -1;
    CHECK(!r.open(c, {b}));
    a = body(1);
    a.sphere.force.x = NAN;
    CHECK(!r.open(c, {a}));
    break;
  }
  case 5: {
    CHECK(r.open(c, {b, a}));
    CHECK(!r.open(c, {}));
    CHECK(r.bodies()[0].sphere.id == 1);
    CHECK(r.bodies().size() == 2);
    break;
  }
  case 6: {
    CHECK(r.open(c, {a}));
    mtb::stage::PhysicsBodyState q;
    CHECK(r.read_stage(1, q) && q.vx == 3);
    CHECK(r.velocity(1, 120, 0));
    CHECK(r.advance(1, tick));
    CHECK(r.bodies()[0].sphere.body.position.x == 1);
    break;
  }
  case 7: {
    CHECK(r.open(c, {}));
    CHECK(r.add_stage({15, 1, 2, 3, 4}));
    CHECK(!r.add_stage({15, 0, 0, 0, 0}));
    CHECK(r.remove_stage(15));
    CHECK(!r.remove_stage(15));
    CHECK(r.bodies().empty());
    break;
  }
  case 8: {
    CHECK(r.open(c, {a}));
    CHECK(r.advance(1, tick));
    auto x = r.checkpoint();
    CHECK(!r.advance(1, tick) && !r.advance(3, tick) && r.checkpoint() == x);
    break;
  }
  case 9: {
    a.sphere.body.inverseMass = 0;
    c.gravity.y = -10;
    CHECK(r.open(c, {a}));
    CHECK(r.advance(1, 250000000));
    CHECK(r.bodies()[0].sphere.body.position.x == 0);
    break;
  }
  case 10: {
    CHECK(r.open(c, {a}));
    CHECK(r.set_force(1, {120, 0, 0}));
    CHECK(r.advance(1, tick));
    CHECK(r.bodies()[0].sphere.body.velocity.x == 4);
    CHECK(!r.set_force(1, {NAN, 1, 1}));
    break;
  }
  case 11: {
    a.angular.velocity.z = 5;
    hit();
    CHECK(r.bodies()[0].angular.orientation.z == 0);
    CHECK(r.bodies()[0].sphere.body.velocity.x < 0);
    break;
  }
  case 12: {
    c.solver.backend = Mode::V2Pro;
    a.sphere.body.velocity.y = 1;
    hit();
    CHECK(r.bodies()[0].angular.velocity.z != 0);
    break;
  }
  case 13: {
    c.solver.backend = Mode::V3Evolution;
    a = body(1, 0, 1200);
    b = body(2, 5);
    b.sphere.body.inverseMass = 0;
    hit();
    CHECK(r.bodies()[0].sphere.body.velocity.x < 0);
    break;
  }
  case 14: {
    CHECK(r.open(c, {a}));
    for (auto m : {Mode::V2Pro, Mode::V3Evolution, Mode::V1}) {
      CHECK(r.switch_to(m) && r.config().solver.backend == m);
      same(r.bodies(), {a});
    }
    CHECK(!r.switch_to(Mode(7)));
    CHECK(r.config().solver.backend == Mode::V1);
    break;
  }
  case 15: {
    CHECK(!r.advance(1, tick));
    CHECK(r.open(c, {a}));
    CHECK(r.close() && !r.active());
    CHECK(r.open(c, {b}) && r.bodies().size() == 1 && r.stats().ticks == 0);
    break;
  }
  case 16: {
    CHECK(r.open(c, {a}));
    for (int i = 1; i <= 4; ++i)
      CHECK(r.advance(i, 250000000));
    CHECK(r.stats().ticks == 120);
    CHECK(std::abs(r.bodies()[0].sphere.body.position.x - 3) < 1e-13);
    break;
  }
  case 17: {
    CHECK(r.open(c, {a}));
    CHECK(r.advance(1, 8333333) && r.stats().ticks == 0 &&
          r.stats().interpolation() < 1);
    CHECK(r.advance(2, 1) && r.stats().ticks == 1 && r.stats().phase == 80);
    break;
  }
  case 18: {
    CHECK(r.open(c, {a}));
    CHECK(!r.advance(1, 250000001));
    CHECK(r.advance(1, 250000000));
    CHECK(r.stats().ticks == 30);
    break;
  }
  case 19: {
    Runtime q;
    CHECK(r.open(c, {a}) && q.open(c, {a}));
    for (U i = 1; i <= 60; ++i)
      CHECK(r.advance(i, i * 1000000000 / 60 - (i - 1) * 1000000000 / 60));
    for (U i = 1; i <= 120; ++i)
      CHECK(q.advance(i, i * 1000000000 / 120 - (i - 1) * 1000000000 / 120));
    same(r.bodies(), q.bodies());
    CHECK(q.stats().ticks == 120);
    break;
  }
  case 20: {
    a = body(1, 1e12 - 1.5, 120);
    CHECK(r.open(c, {a}));
    auto old = r.checkpoint();
    CHECK(!r.advance(1, 16666667));
    CHECK(old == r.checkpoint());
    CHECK(r.velocity(1, -120, 0) && r.advance(1, tick));
    break;
  }
  case 21: {
    c.budget_bytes = Runtime::estimate(2) - 1;
    CHECK(!r.open(c, {a, b}));
    CHECK(r.open(c, {a}));
    CHECK(!r.add_stage({2, 10, 0, 0, 0}));
    break;
  }
  case 22: {
    c.budget_bytes = 32ull << 30;
    CHECK(!r.open(c, spaced(Runtime::max_bodies + 1)));
    CHECK(r.open(c, spaced(Runtime::max_bodies)));
    CHECK(r.advance(1, tick));
    break;
  }
  case 23: {
    Config probe = c;
    probe.wave = 32;
    probe.solver.backend = Mode::V2Pro;
    Runtime empty_ranges;
    CHECK(empty_ranges.open(probe, spaced(128), reference));
    CHECK(empty_ranges.advance(1, tick));
    CHECK(empty_ranges.stats().accepted == 1 &&
          empty_ranges.stats().contacts == 0);
    Runtime q;
    auto s = spaced(128);
    CHECK(q.open(c, s));
    c.workers = 4;
    CHECK(r.open(c, s));
    for (int i = 1; i <= 8; ++i) {
      CHECK(r.advance(i, tick) && q.advance(i, tick));
      same(r.bodies(), q.bodies());
    }
    CHECK(r.stats().parallel > 0);
    break;
  }
  case 24: {
    CHECK(r.open(c, {a}));
    std::atomic<int> done{};
    std::vector<std::thread> jobs;
    for (int i = 0; i < 16; ++i)
      jobs.emplace_back([&] {
        if (r.advance(1, tick))
          ++done;
      });
    for (auto &t : jobs)
      t.join();
    CHECK(done == 1 && r.stats().ticks == 1);
    break;
  }
  case 25: {
    c.workers = 9;
    CHECK(!r.open(c, {}));
    c.workers = 0;
    CHECK(!r.open(c, {}));
    c.workers = 1;
    c.budget_bytes = (32ull << 30) + 1;
    CHECK(!r.open(c, {}));
    break;
  }
  case 26: {
    c.wave = 32;
    hit();
    CHECK(r.stats().accepted == 0 && r.stats().rejected > 0);
    break;
  }
  case 27:
  case 28: {
    c.wave = n == 27 ? 32 : 64;
    CHECK(r.open(c, {a, b}, reference) && r.advance(1, tick));
    CHECK(r.stats().accepted == c.solver.iterations && !r.stats().rejected &&
          r.stats().contacts == 1);
    break;
  }
  case 29: {
    c.wave = 32;
    CHECK(r.open(c, {a, b}, missing) && r.advance(1, tick));
    CHECK(r.stats().rejected > 0 && r.stats().contacts == 1 &&
          r.bodies()[0].sphere.body.velocity.x < 0);
    break;
  }
  case 30: {
    c.wave = 64;
    c.solver.backend = Mode::V3Evolution;
    CHECK(r.open(c, {a, b}, fault));
    CHECK(r.advance(1, tick));
    CHECK(r.stats().rejected > 0 && r.stats().contacts == 1);
    break;
  }
  case 31: {
    for (unsigned i = 0; i < 5; ++i) {
      c.studio = Studio(i);
      CHECK(r.open(c, {a}) && r.advance(1, tick));
      CHECK(r.config().studio == Studio(i));
      r.close();
    }
    c.studio = Studio(5);
    CHECK(!r.open(c, {}));
    break;
  }
  case 32: {
    CHECK(mtb::sim_make::engines.size() == 6);
    for (auto &profile : mtb::sim_make::engines)
      for (unsigned k = 0; k < 3; ++k) {
        c.project.engine = profile.id;
        c.solver.backend = Mode(k);
        CHECK(r.open(c, {a}));
        CHECK(r.advance(1, tick));
        auto x = r.checkpoint();
        r.close();
        CHECK(r.recover(x));
        CHECK(r.config().project.engine == profile.id &&
              r.config().solver.backend == Mode(k));
        r.close();
      }
    break;
  }
  case 33: {
    c.project.engine = Profile::SurvivalHorror;
    c.project.local_players = 2;
    CHECK(r.open(c, {a}));
    r.close();
    c.project.online_enabled = true;
    c.remote_players = 1;
    CHECK(!r.open(c, {a}));
    c.project.local_players = 1;
    CHECK(r.open(c, {a}));
    r.close();
    mtb::hybrid::HybridInputRouter map;
    std::array<mtb::input::GamepadState, 4> states{};
    std::array<mtb::hybrid::PlayerActions, 4> out{};
    CHECK(map.route(Profile::SurvivalHorror, 2, states, out) &&
          !map.route(Profile::SurvivalHorror, 3, states, out));
    c.project.engine = Profile::FPS;
    c.project.local_players = 4;
    c.remote_players = 5;
    CHECK(r.open(c, {}));
    r.close();
    ++c.remote_players;
    CHECK(!r.open(c, {}));
    break;
  }
  case 34: {
    for (unsigned i = 0; i < 3; ++i) {
      c.assistance = Assistance(i);
      CHECK(r.open(c, {a}));
      unsigned count = 0;
      bool ok = r.suggest(1, [&](auto...) {
        ++count;
        return Vec{120, 0, 0};
      });
      CHECK(ok == (i != 0) && count == (i != 0));
      CHECK(r.advance(1, tick));
      CHECK(r.bodies()[0].sphere.body.velocity.x == (i == 0   ? 3
                                                     : i == 1 ? 4
                                                              : 3.5));
      r.close();
    }
    break;
  }
  case 35: {
    c.assistance = Assistance::Hybrid;
    CHECK(r.open(c, {a}));
    CHECK(!r.suggest(1, [](auto...) { return Vec{NAN, 1, 1}; }));
    CHECK(!r.suggest(1, [&](auto...) {
      r.advance(1, tick);
      return Vec{1, 1, 1};
    }));
    CHECK(r.bodies()[0].sphere.force.x == 0);
    break;
  }
  case 36: {
    c.assistance = Assistance::LocalAI;
    c.studio = Studio::Movie;
    a.angular.velocity.z = 1;
    c.solver.backend = Mode::V2Pro;
    CHECK(r.open(c, {a}) && r.advance(1, tick));
    auto x = r.checkpoint();
    r.close();
    CHECK(r.recover(x));
    CHECK(x == r.checkpoint());
    break;
  }
  case 37: {
    hit();
    auto x = r.checkpoint();
    CHECK(r.advance(2, tick));
    auto y = r.checkpoint();
    CHECK(r.recover(x) && r.stats().contacts == 1);
    CHECK(r.advance(2, tick) && r.checkpoint() == y);
    break;
  }
  case 38: {
    hit();
    auto x = r.checkpoint();
    for (size_t i = 0; i < x.size(); ++i) {
      auto y = x;
      y[i] ^= 1;
      CHECK(!r.recover(y) && !r.recover(std::string_view(x).substr(0, i)));
    }
    CHECK(x == r.checkpoint());
    break;
  }
  case 39: {
    hit();
    auto x = r.checkpoint();
    auto fix = [](std::string &y) {
      U h = 14695981039346656037ull;
      for (size_t j = 0; j < y.size() - 8; ++j)
        h = (h ^ (unsigned char)y[j]) * 1099511628211ull;
      for (int i = 0; i < 8; ++i)
        y[y.size() - 8 + i] = char(h >> (i * 8));
    };
    auto y = x;
    y[y.find("HYBRID 9") + 7] = '8';
    fix(y);
    CHECK(!r.recover(y));
    y = x;
    y[y.size() - 16] = 0;
    fix(y);
    CHECK(!r.recover(y));
    CHECK(r.checkpoint() == x);
    break;
  }
  case 40: {
    c.project.project_name = "MTBX V9 recovery";
    CHECK(r.open(c, {a}));
    auto project = r.project_v9();
    auto x = r.checkpoint();
    CHECK(!r.recover(project));
    Runtime q;
    CHECK(q.recover(x));
    CHECK(q.project_v9() == project &&
          q.config().project.project_name == c.project.project_name);
    q.close();
    Config fresh;
    CHECK(!q.open_v9("MTBHYBRID 8\n", fresh, {a}));
    CHECK(q.open_v9(project, fresh, {a}) && q.project_v9() == project);
    CHECK(q.advance(1, tick));
    q.close();
    auto ai = project;
    const auto pos = ai.find("\n0 0 0 0 0\n");
    CHECK(pos != std::string::npos);
    ai.replace(pos + 1, 9,
               "1 1 0 1 1\n\"local://existing\" \"v1\" \"retained lesson\"");
    CHECK(!q.open_v9(ai, fresh, {a}));
    fresh.assistance = Assistance::Hybrid;
    CHECK(q.open_v9(ai, fresh, {a}) && q.project_v9() == ai);
    CHECK(q.recover(q.checkpoint()) && q.project_v9() == ai);
    break;
  }
  case 41: {
    auto s = spaced(32);
    Runtime q;
    CHECK(r.open(c, s));
    std::reverse(s.begin(), s.end());
    CHECK(q.open(c, s));
    CHECK(r.advance(1, tick) && q.advance(1, tick));
    CHECK(r.checkpoint() == q.checkpoint());
    break;
  }
  case 42: {
    std::mt19937 rng(45);
    for (int j = 0; j < 100; ++j) {
      std::vector<sdkcore::SphereBody> v;
      for (int k = 0; k < 64; ++k)
        v.push_back(body(k + 1, int(rng() % 40) - 20).sphere);
      std::vector<std::pair<size_t, size_t>> expected;
      for (size_t i = 0; i < v.size(); ++i)
        for (size_t k = i + 1; k < v.size(); ++k)
          if (std::abs(v[i].body.position.x - v[k].body.position.x) <= 2)
            expected.emplace_back(i, k);
      sdkcore::RangePlan plan{1, 32, reference};
      sdkcore::RangeScope scope(plan);
      CHECK(sdkcore::broad_pairs(v) == expected);
      CHECK(plan.accepted == 1);
      plan.adaptive_axis = true;
      for (auto &z : v) {
        const double x = z.body.position.x;
        z.body.position = (j % 2) ? Vec{0, x, 0} : Vec{0, 0, x};
      }
      CHECK(sdkcore::sweep_axis(v) == (j % 2 ? 1u : 2u));
      CHECK(sdkcore::broad_pairs(v) == expected);
      CHECK(sdkcore::swept_pairs(v, Runtime::step) == expected);
      for (auto &z : v)
        z.body.velocity = {double(int(rng() % 400) - 200),
                           double(int(rng() % 400) - 200),
                           double(int(rng() % 400) - 200)};
      auto pairs = sdkcore::swept_pairs(v, Runtime::step);
      for (size_t i = 0; i < v.size(); ++i)
        for (size_t k = i + 1; k < v.size(); ++k) {
          auto &u = v[i].body;
          auto &w = v[k].body;
          if (sdkcore::sphere_toi(u.position, u.velocity, 1, w.position,
                                  w.velocity, 1, Runtime::step))
            CHECK(std::binary_search(pairs.begin(), pairs.end(),
                                     std::make_pair(i, k)));
        }
    }
    break;
  }
  case 43: {
    for (int i = 0; i < 100; ++i) {
      c.solver.backend = Mode(i % 3);
      CHECK(r.open(c, {a}));
      CHECK(r.advance(1, tick));
      CHECK(r.close());
      CHECK(!r.active() && r.checkpoint().empty());
    }
    break;
  }
  case 44: {
    for (unsigned j = 0; j < 3; ++j) {
      c.solver.backend = Mode(j);
      CHECK(r.open(c, spaced(8)));
      for (int i = 1; i <= 1200; ++i)
        CHECK(r.advance(i, tick));
      CHECK(r.stats().ticks == 1200);
      r.close();
    }
    break;
  }
  case 45: {
    unsigned routes = 0;
    for (unsigned s = 0; s < 5; ++s)
      for (auto profile : mtb::sim_make::engines)
        for (unsigned m = 0; m < 3; ++m)
          for (unsigned ai = 0; ai < 3; ++ai) {
            c.project.engine = profile.id;
            c.studio = Studio(s);
            c.solver.backend = Mode(m);
            c.assistance = Assistance(ai);
            CHECK(r.open(c, {a}));
            CHECK(r.advance(1, tick));
            auto x = r.checkpoint();
            CHECK(r.recover(x) && r.advance(2, tick));
            CHECK(r.stats().ticks == 2);
            r.close();
            ++routes;
          }
    CHECK(routes == 270);
    break;
  }
#ifdef MTBX_HIP
  case 46: {
    c.wave = MTBX_WAVE;
    CHECK(r.open(c, {a, b}, hip_ranges) && r.advance(1, tick));
    CHECK(r.stats().accepted > 0 && !r.stats().rejected &&
          r.stats().contacts == 1);
    break;
  }
#endif
  default:
    throw std::runtime_error("unknown milestone");
  }
}
int main(int argc, char **argv) {
  try {
    if (argc != 2)
      return 2;
    int n = std::stoi(argv[1]);
    if (n)
      check(n);
    else
      for (int j = 1; j <= 45; ++j) {
        check(j);
        std::cout << "PASS V" << j << "\n";
      }
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL " << e.what() << "\n";
    return 1;
  }
}
