// © 2026 MTBSTUDIOX
#include "mtbx45.hpp"
#include "hybrid_engine.hpp"
#include "solver.hpp"
#include "codec.hpp"
#include <bit>
#include <limits>
#include <mutex>
#include <sstream>
namespace mtb::physics45 {
namespace {
using U = std::uint64_t;
using Cache = sdkcore::ContactCache;
constexpr U billion = 1000000000, limit = 128ull << 20;
constexpr auto backend_ids =
    std::array{Backend::MTBX1, Backend::MTBX2, Backend::MTBX3};
constexpr auto providers =
    std::array{settings::Physics::MTBX1, settings::Physics::MTBX2,
               settings::Physics::MTBX3};
bool bounded(Vec v) {
  return sdkcore::finite(v) &&
         std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)}) <= 1.e12;
}
bool valid(const Body &b) {
  auto &s = b.sphere;
  auto &a = b.angular;
  if (!s.id || !bounded(s.body.position) || !bounded(s.body.velocity) ||
      !bounded(s.force) || !bounded(a.velocity) ||
      !(s.radius > 0 && s.radius <= 1e9) ||
      !(s.body.inverseMass >= 0 && s.body.inverseMass <= 1e12) ||
      !(a.inverseInertia >= 0 && a.inverseInertia <= 1e12))
    return false;
  sdkcore::inverse_inertia_world(b.inertia, a.orientation, {});
  return true;
}
bool allowed(const Config &c) {
  auto &s = c.solver;
  auto &p = c.project;
  return sim_make::EngineRegistry{}.validate(p) &&
         p.physics == stage::PhysicsProvider::MTBX &&
         p.project_name.find('\0') == std::string::npos &&
         c.remote_players <= 9 - p.local_players &&
         (!c.remote_players || p.online_enabled) &&
         (p.engine != Profile::SurvivalHorror ||
          p.local_players + c.remote_players <= 2) &&
         unsigned(c.studio) < 5 && unsigned(c.assistance) < 3 &&
         unsigned(s.backend) < 3 && bounded(c.gravity) &&
         (s.restitution >= 0 && s.restitution <= 1) &&
         (s.friction >= 0 && s.friction <= 100) && s.iterations >= 1 &&
         s.iterations <= 64 && s.budget >= 1 && s.budget <= 4096 &&
         c.workers >= 1 && c.workers <= 8 &&
         (!c.wave || c.wave == 32 || c.wave == 64) &&
         c.budget_bytes <= (32ull << 30);
}
struct World {
  Scene scene;
  Cache contacts;
  std::optional<advanced::State> solver;
  Stats stats;
};
auto lookup(Scene &s, U id) {
  auto it = std::lower_bound(s.begin(), s.end(), id, [](const Body &b, U n) {
    return b.sphere.id < n;
  });
  return it != s.end() && it->sphere.id == id ? it : s.end();
}
// All fields use fixed-width little-endian words. Do not dump native structs.
struct Bytes {
  std::string data = "MTBX45-V9\n";
  void put(U n) {
    for (int i = 0; i < 8; ++i)
      data.push_back(char((n >> (8 * i)) & 255));
  }
  void real(double x) { put(std::bit_cast<U>(x)); }
  void vec(Vec v) {
    real(v.x);
    real(v.y);
    real(v.z);
  }
};
U checksum(std::string_view x) {
  U h = 14695981039346656037ull;
  for (unsigned char b : x)
    h = (h ^ b) * 1099511628211ull;
  return h;
}
struct Reader {
  std::string_view v;
  std::string_view take(U n) {
    if (n > v.size())
      throw std::invalid_argument("truncated");
    auto x = v.substr(0, n);
    v.remove_prefix(n);
    return x;
  }
  U get() {
    U n = 0;
    int k = 0;
    for (unsigned char c : take(8)) {
      n |= U(c) << k;
      k += 8;
    }
    return n;
  }
  unsigned readSmallUnsigned() {
    U x = get();
    if (x > 0x7fffffff)
      throw std::invalid_argument("range");
    return unsigned(x);
  }
  double real() { return std::bit_cast<double>(get()); }
  Vec vec() { return {real(), real(), real()}; }
};
} // namespace
U Runtime::estimate(std::size_t n) noexcept {
  if (n > max_bodies)
    return UINT64_MAX;
  // Include dense pairs, multiple contact maps, solver copies and range
  // buffers.
  return 65536 + U(n) * 4096 + U(n) * (n ? n - 1 : 0) / 2 * 448;
}
struct Runtime::Impl {
  mutable std::mutex m;
  struct Session {
    Config cfg;
    World world;
    Kernel kernel = nullptr;
    std::unique_ptr<sdkcore::BoundsPool> pool;
    hybrid::HybridEngine host;
    stage::PhysicsBridge bridge;
    World *pending = nullptr;
    sdkcore::RangePlan *plan = nullptr;
    std::optional<Mode> live;
    Session() = default;
    Session(const Session &) = delete;
    ~Session() { host.shutdown(); }
    bool install(Config c, Scene s, Kernel k, std::string_view saved = {}) {
      if (!allowed(c) || estimate(s.size()) > c.budget_bytes)
        return false;
      std::sort(s.begin(), s.end(), [](const auto &a, const auto &b) {
        return a.sphere.id < b.sphere.id;
      });
      U last = 0;
      for (auto &b : s) {
        if (!valid(b) || b.sphere.id <= last)
          return false;
        last = b.sphere.id;
      }
      if (c.workers > 1)
        pool = std::make_unique<sdkcore::BoundsPool>(c.workers - 1);
      cfg = c;
      world.scene = std::move(s);
      kernel = k;
      auto &registry = host.services().physics();
      for (unsigned i = 0; i < 3; ++i) {
        if (!registry.add(
                backend_ids[i], [] { return true; },
                [this, i] {
                  if (live)
                    return false;
                  live = Mode(i);
                  return true;
                },
                [this] { live.reset(); }))
          return false;
      }
      if (saved.empty()) {
        if (!host.create_project(c.project))
          return false;
        if (c.assistance != Assistance::Native &&
            !host.project().configure_ai(sim_make::AiProvider::Local, true,
                                         false))
          return false;
      } else {
        if (!saved.starts_with("MTBHYBRID 9\n"))
          return false;
        std::istringstream in{std::string(saved)};
        in.imbue(std::locale::classic());
        if (!host.load_project(in))
          return false;
        cfg.project = host.project().setup();
        if (!allowed(cfg) ||
            host.project().ai().enabled() !=
                (c.assistance != Assistance::Native) ||
            host.project().ai().provider() == sim_make::AiProvider::Remote)
          return false;
      }
      settings::Preferences pref;
      pref.physics = providers[unsigned(c.solver.backend)];
      pref.online = cfg.project.online_enabled;
      pref.compute = c.wave ? settings::Compute::GPU : settings::Compute::CPU;
      if (!host.configure(pref) || host.start_physics() != Activation::Active ||
          live != c.solver.backend)
        return false;
      stage::PhysicsCallbacks cb;
      cb.ready = [this] { return live.has_value(); };
      cb.add_body = [this](const stage::PhysicsBodyState &x) {
        auto &v = world.scene;
        if (world.solver || estimate(v.size() + 1) > cfg.budget_bytes ||
            lookup(v, x.object_id) != v.end())
          return false;
        Body b{};
        b.sphere = {x.object_id, {{x.x, x.y, 0}, {x.vx, x.vy, 0}, 1}, .5, {}};
        if (!valid(b))
          return false;
        v.insert(std::lower_bound(
                     v.begin(), v.end(), x.object_id,
                     [](const Body &a, U id) { return a.sphere.id < id; }),
                 b);
        return true;
      };
      cb.set_velocity = [this](U id, double x, double y) {
        return change(id, x, y, true);
      };
      cb.set_position = [this](U id, double x, double y) {
        return change(id, x, y, false);
      };
      cb.read_body = [this](U id, stage::PhysicsBodyState &out) {
        auto i = lookup(world.scene, id);
        if (i == world.scene.end())
          return false;
        auto &b = i->sphere.body;
        out = {id, b.position.x, b.position.y, b.velocity.x, b.velocity.y};
        return true;
      };
      cb.remove_body = [this](U id) {
        auto i = lookup(world.scene, id);
        if (i == world.scene.end())
          return false;
        if(world.solver)return false;
        Cache kept;
        world.contacts.visit_ages([&](U a, U b, U age) {
          if (id != a && id != b)
            kept.restore_age(a, b, age);
        });
        world.contacts = std::move(kept);
        world.scene.erase(i);
        world.stats.contacts = world.contacts.size();
        return true;
      };
      cb.step = [this](double dt) {
        if (!pending || !plan || dt != step || live != cfg.solver.backend)
          return false;
        sdkcore::RangeScope scope(*plan);
        if(pending->solver)advanced::tick(*pending->solver,pending->scene,pending->contacts,cfg,dt);
        else sdkcore::step_backend(pending->scene, pending->contacts, cfg.gravity,
                              dt, cfg.solver);
        for (auto &b : pending->scene)
          if (!valid(b))
            return false;
        ++pending->stats.ticks;
        return true;
      };
      cb.clear = [this] { world = World{}; };
      remove = cb.remove_body;
      return bridge.select(stage::PhysicsProvider::MTBX, cb);
    }
    std::function<bool(U)> remove;
    bool change(U id, double x, double y, bool vel) {
      auto i = lookup(world.scene, id);
      if (i == world.scene.end() || !bounded({x, y, 0}))
        return false;
      auto &b = i->sphere.body;
      auto &v = vel ? b.velocity : b.position;
      v.x = x;
      v.y = y;
      return true;
    }
    bool advance(U frame, U ns) {
      auto &old = world.stats;
      if (!live || !frame || frame - 1 != old.frame || ns > 250000000)
        return false;
      U total = old.phase + ns * 120, count = total / billion;
      if (old.ticks > UINT64_MAX - count)
        return false;
      World next = world;
      auto candidate = bridge;
      sdkcore::RangePlan ranges{cfg.workers, cfg.wave, kernel, pool.get()};
      ranges.adaptive_axis = true;
      pending = &next;
      plan = &ranges;
      struct Reset {
        Session &s;
        ~Reset() {
          s.pending = nullptr;
          s.plan = nullptr;
        }
      } reset{*this};
      for (U j = 0; j < count; ++j)
        if (!candidate.advance(step))
          return false;
      if (next.stats.ticks != old.ticks + count)
        return false;
      next.stats.frame = frame;
      next.stats.phase = total % billion;
      next.stats.contacts = next.contacts.size();
      next.stats.accepted = ranges.accepted;
      next.stats.rejected = ranges.rejected;
      next.stats.parallel = ranges.parallel;
      world = std::move(next);
      return true;
    }
    std::string project() const {
      std::ostringstream out;
      out.imbue(std::locale::classic());
      if (!host.save_project(out))
        throw std::runtime_error("project save");
      return out.str();
    }
    std::string pack() const;
  };
  std::unique_ptr<Session> s;
  U revision = 0;
};
std::string Runtime::Impl::Session::pack() const {
  Bytes out;
  auto project_data = project();
  out.put(project_data.size());
  out.data += project_data;
  out.put(unsigned(cfg.studio));
  out.put(unsigned(cfg.assistance));
  out.put(unsigned(cfg.solver.backend));
  auto &s = cfg.solver;
  out.real(s.restitution);
  out.real(s.friction);
  out.put(s.iterations);
  out.put(s.budget);
  out.vec(cfg.gravity);
  out.put(cfg.workers);
  out.put(cfg.wave);
  out.put(cfg.remote_players);
  out.put(cfg.budget_bytes);
  out.put(world.stats.frame);
  out.put(world.stats.ticks);
  out.put(world.stats.phase);
  out.put(world.scene.size());
  for (auto &b : world.scene) {
    auto &x = b.sphere;
    out.put(x.id);
    out.vec(x.body.position);
    out.vec(x.body.velocity);
    out.real(x.body.inverseMass);
    out.real(x.radius);
    out.vec(x.force);
    auto &q = b.angular.orientation;
    out.real(q.w);
    out.real(q.x);
    out.real(q.y);
    out.real(q.z);
    out.vec(b.angular.velocity);
    out.real(b.angular.inverseInertia);
    auto &m = b.inertia;
    for (double n : {m.xx, m.yy, m.zz, m.xy, m.xz, m.yz})
      out.real(n);
  }
  out.put(world.contacts.size());
  world.contacts.visit_ages([&](U a, U b, U age) {
    out.put(a);
    out.put(b);
    out.put(age);
  });
  if(world.solver){out.data.replace(0,10,"MTBX60-V9\n");advanced::encode(out,*world.solver);}
  if (out.data.size() > limit - 8)
    throw std::length_error("checkpoint size");
  out.put(checksum(out.data));
  return out.data;
}
Runtime::Runtime() : p(std::make_unique<Impl>()) {}
Runtime::~Runtime() = default;
bool Runtime::open(const Config &c, Scene v, Kernel k) try {
  std::lock_guard lock(p->m);
  if (p->s)
    return false;
  auto session = std::make_unique<Impl::Session>();
  if (!session->install(c, std::move(v), k))
    return false;
  p->s = std::move(session);
  ++p->revision;
  return true;
} catch (...) {
  return false;
}
bool Runtime::open_v9(std::string_view project, Config physics, Scene scene,
                      Kernel k) try {
  std::lock_guard lock(p->m);
  if (p->s || project.empty() || project.size() > limit)
    return false;
  auto session = std::make_unique<Impl::Session>();
  physics.project = sim_make::ProjectSetup{"MTBX"};
  physics.project.online_enabled = physics.remote_players != 0;
  if (!session->install(physics, std::move(scene), k, project))
    return false;
  p->s = std::move(session);
  ++p->revision;
  return true;
} catch (...) {
  return false;
}
bool Runtime::switch_to(Mode mode) try {
  std::lock_guard lock(p->m);
  if (!p->s || unsigned(mode) >= 3)
    return false;
  auto &s = *p->s;
  if (s.live == mode)
    return true;
  if (s.host.change_physics(providers[unsigned(mode)]) != Activation::Active ||
      s.live != mode)
    return false;
  s.cfg.solver.backend = mode;
  if(s.world.solver){s.world.solver->impulses.clear();s.world.solver->quiet.clear();s.world.solver->last={};}
  ++p->revision;
  return true;
} catch (...) {
  return false;
}
bool Runtime::configure_solver(advanced::Setup setup)try{
 std::lock_guard lock(p->m);if(!p->s)return false;
 advanced::State s;s.options=std::move(setup);
 auto& w=p->s->world;advanced::validate(s,w.scene,p->s->cfg);
 w.solver=std::move(s);w.contacts={};w.stats.contacts=0;++p->revision;return true;
}catch(...){return false;}
bool Runtime::tune_iterations(unsigned lo,unsigned hi,const Tuner& tune)try{
 std::unique_lock lock(p->m);
 if(!p->s||!p->s->world.solver||!tune||!lo||lo>hi||hi>64)return false;
 auto& s=*p->s;auto ai=s.cfg.assistance;
 if(ai==Assistance::Native)return false;
 auto st=s.world.stats;auto diag=s.world.solver->last;
 auto mode=s.cfg.solver.backend;auto revision=p->revision;
 lock.unlock();auto choice=tune(mode,st,diag);lock.lock();
 if(revision!=p->revision||!choice||*choice<lo||*choice>hi)return false;
 auto& n=s.cfg.solver.iterations;
 n=ai==Assistance::Hybrid?std::clamp((n+*choice+1)/2,lo,hi):*choice;
 ++p->revision;return true;
}catch(...){return false;}
bool Runtime::clear_solver(){
 std::lock_guard lock(p->m);if(!p->s||!p->s->world.solver)return false;
 auto& w=p->s->world;w.solver.reset();w.contacts={};w.stats.contacts=0;++p->revision;return true;
}
std::optional<advanced::State> Runtime::solver_state()const{
 std::lock_guard lock(p->m);if(!p->s)return {};return p->s->world.solver;
}
bool Runtime::close() {
  std::lock_guard lock(p->m);
  p->s.reset();
  ++p->revision;
  return true;
}
bool Runtime::active() const {
  std::lock_guard lock(p->m);
  return p->s && p->s->live.has_value();
}
Stats Runtime::stats() const {
  std::lock_guard lock(p->m);
  return p->s ? p->s->world.stats : Stats{};
}
Scene Runtime::bodies() const {
  std::lock_guard lock(p->m);
  return p->s ? p->s->world.scene : Scene{};
}
Config Runtime::config() const {
  std::lock_guard lock(p->m);
  return p->s ? p->s->cfg : Config{};
}
bool Runtime::advance(U frame, U ns) try {
  std::lock_guard lock(p->m);
  if (!p->s || !p->s->advance(frame, ns))
    return false;
  ++p->revision;
  return true;
} catch (...) {
  return false;
}
bool Runtime::impulse(U id,Vec value,Vec offset)try{
 std::lock_guard lock(p->m);
 if(!p->s||!bounded(value)||!bounded(offset))return false;
 auto& session=*p->s;
 auto& world=session.world;
 if(!world.solver||!world.solver->options.dynamics.enabled)return false;
 auto it=lookup(world.scene,id);
 if(it==world.scene.end()||!it->sphere.body.inverseMass)return false;
 auto candidate=*it;
 auto& shapes=world.solver->options.shapes;
 auto shape=shapes.find(id);
 if(session.cfg.solver.backend==Mode::V1||(shape!=shapes.end()&&shape->second.shape==advanced::Shape::Box))offset={};
 sdkcore::contact_impulse(candidate.sphere.body,candidate.angular,candidate.inertia,offset,value);
 if(!valid(candidate))return false;
 *it=candidate;world.solver->quiet.erase(id);
 ++p->revision;return true;
}catch(...){return false;}
bool Runtime::set_force(U id, Vec f) {
  std::lock_guard lock(p->m);
  if (!p->s || !bounded(f))
    return false;
  auto &v = p->s->world.scene;
  auto i = lookup(v, id);
  if (i == v.end())
    return false;
  i->sphere.force = f;
  ++p->revision;
  return true;
}
bool Runtime::suggest(U id, const Advisor &advice) try {
  std::unique_lock lock(p->m);
  if (!p->s || !advice || p->s->cfg.assistance == Assistance::Native)
    return false;
  auto &s = *p->s;
  auto i = lookup(s.world.scene, id);
  if (i == s.world.scene.end())
    return false;
  const U rev = p->revision;
  auto copy = *i;
  auto studio = s.cfg.studio;
  auto profile = s.cfg.project.engine;
  auto tick = s.world.stats.ticks;
  auto mode = s.cfg.assistance;
  lock.unlock();
  auto proposed = advice(studio, profile, tick, copy);
  lock.lock();
  if (!proposed || !bounded(*proposed) || rev != p->revision)
    return false;
  auto force =
      mode == Assistance::Hybrid
          ? sdkcore::mul(sdkcore::plus(copy.sphere.force, *proposed), 0.5)
          : *proposed;
  i->sphere.force = force;
  ++p->revision;
  return true;
} catch (...) {
  return false;
}
bool Runtime::add_stage(const stage::PhysicsBodyState &b) {
  std::lock_guard lock(p->m);
  if (!p->s || !p->s->bridge.add_body(b))
    return false;
  ++p->revision;
  return true;
}
bool Runtime::remove_stage(U id) try {
  std::lock_guard lock(p->m);
  if (!p->s || !p->s->remove(id))
    return false;
  ++p->revision;
  return true;
} catch (...) {
  return false;
}
bool Runtime::read_stage(U id, stage::PhysicsBodyState &out) const {
  std::lock_guard lock(p->m);
  return p->s && p->s->bridge.read(id, out);
}
bool Runtime::velocity(U id, double x, double y) {
  std::lock_guard lock(p->m);
  if (!p->s || !p->s->bridge.set_velocity(id, x, y))
    return false;
  ++p->revision;
  return true;
}
std::string Runtime::project_v9() const {
  std::lock_guard lock(p->m);
  return p->s ? p->s->project() : "";
}
std::string Runtime::checkpoint() const {
  std::lock_guard lock(p->m);
  return p->s ? p->s->pack() : "";
}
bool Runtime::recover(std::string_view bytes, Kernel k) try {
  std::lock_guard lock(p->m);
  if (bytes.size() < 18 || bytes.size() > limit)
    return false;
  Reader r{bytes.substr(0, bytes.size() - 8)};
  bool extended=r.v.starts_with("MTBX60-V9\n");
  if (checksum(r.v) != Reader{bytes.substr(bytes.size() - 8)}.get() ||
      r.take(10) != (extended?"MTBX60-V9\n":"MTBX45-V9\n"))
    return false;
  auto project = r.take(r.get());
  Config c;
  c.studio = Studio(r.readSmallUnsigned());
  c.assistance = Assistance(r.readSmallUnsigned());
  c.solver.backend = Mode(r.readSmallUnsigned());
  c.solver.restitution = r.real();
  c.solver.friction = r.real();
  c.solver.iterations = r.readSmallUnsigned();
  c.solver.budget = r.readSmallUnsigned();
  c.gravity = r.vec();
  c.workers = r.readSmallUnsigned();
  c.wave = r.readSmallUnsigned();
  c.remote_players = r.readSmallUnsigned();
  c.budget_bytes = r.get();
  Stats st;
  st.frame = r.get();
  st.ticks = r.get();
  st.phase = r.get();
  if (st.phase >= billion || (!st.frame && (st.ticks || st.phase)) ||
      (st.frame <= UINT64_MAX / 30 &&
       (st.ticks > st.frame * 30 || (st.ticks == st.frame * 30 && st.phase))))
    return false;
  U n = r.get();
  if (n > max_bodies || estimate(n) > c.budget_bytes)
    return false;
  Scene v(n);
  U last = 0;
  for (auto &b : v) {
    auto &x = b.sphere;
    x.id = r.get();
    if (x.id <= last)
      return false;
    last = x.id;
    x.body.position = r.vec();
    x.body.velocity = r.vec();
    x.body.inverseMass = r.real();
    x.radius = r.real();
    x.force = r.vec();
    b.angular.orientation = {r.real(), r.real(), r.real(), r.real()};
    b.angular.velocity = r.vec();
    b.angular.inverseInertia = r.real();
    b.inertia = {r.real(), r.real(), r.real(), r.real(), r.real(), r.real()};
  }
  U count = r.get();
  if (count > n * (n ? n - 1 : 0) / 2 || (extended?r.v.size()<count*24:r.v.size()!=count*24))
    return false;
  Cache cache;
  for (U i = 0; i < count; ++i) {
    U a = r.get(), b = r.get(), age = r.get();
    if (lookup(v, a) == v.end() || lookup(v, b) == v.end() || age > st.ticks)
      return false;
    cache.restore_age(a, b, age);
  }
  auto next = std::make_unique<Impl::Session>();
  // The actual player counts are validated again after the V9 project loads.
  c.project.online_enabled = c.remote_players != 0;
  if (!next->install(c, std::move(v), k, project))
    return false;
  if(extended){auto state=advanced::decode(r);advanced::validate(state,next->world.scene,next->cfg);next->world.solver=std::move(state);}
  st.contacts = cache.size();
  next->world.stats = st;
  next->world.contacts = std::move(cache);
  p->s.swap(next);
  ++p->revision;
  return true;
} catch (...) {
  return false;
}
} // namespace mtb::physics45
