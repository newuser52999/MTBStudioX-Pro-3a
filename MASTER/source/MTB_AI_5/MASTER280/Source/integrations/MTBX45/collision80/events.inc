// Included in the existing solver's private namespace. Reuse contact impulses,
// the SDK sweeps, and the same pending scene. No independent physics clock.
using Sensors = std::set<std::pair<Id, Id>>;
void updateSensors(State &s, Sensors &next) {
  require(next.size() <= 32768);
  for (auto p : next)
    if (s.sensors.contains(p))
      ++s.last.stayed;
    else
      ++s.last.entered;
  s.last.exited = unsigned(s.sensors.size()) - s.last.stayed;
  s.sensors.swap(next);
}
void continuous80(Scene &v, State &s, sc::ContactCache &cache,
                  const Config &cfg, double dt) {
  auto velocity = [](const Body &b) {
    return mass(b) ? b.sphere.body.velocity : V{};
  };
  for (auto &b : v)
    if (mass(b)) {
      auto p = pos(b);
      sc::step(b.sphere.body, b.sphere.force, cfg.gravity, dt);
      b.sphere.body.position = p;
    }
  auto move = [&](double h) {
    if (!h)
      return;
    for (auto &b : v)
      if (mass(b)) {
        b.sphere.body.position = pos(b) + velocity(b) * h;
        if (spin(cfg, shape(s, b)))
          sc::step_gyro(b.angular, b.inertia, {}, h);
      }
  };
  cache.begin();
  s.impulses.clear();
  Sensors seen;
  double left = dt;
  contact::Tree tree;
  while (left > 0) {
    auto candidate = pairs(v, s, tree, left);
    double best = 2;
    Pair pair{};
    Hit hit{};
    std::vector<std::pair<double, Pair>> through;
    for (auto [i, j] : candidate) {
      auto &a = v[i];
      auto &b = v[j];
      auto &x = shape(s, a);
      auto &y = shape(s, b);
      auto va = velocity(a), vb = velocity(b);
      double t = 2;
      Hit h;
      if (x.shape == Shape::Sphere || y.shape == Shape::Sphere) {
        bool flip = x.shape != Shape::Sphere;
        auto &z = flip ? b : a;
        auto q = contact::cast(pos(z), (flip ? vb - va : va - vb) * left,
                               z.sphere.radius, flip ? a : b, flip ? x : y);
        if (!q)
          continue;
        t = q->time;
        h = {flip ? q->normal : -q->normal, 0,
             q->point + (flip ? va : vb) * (t * left), true};
      } else {
        auto z =
            sc::sweep_boxes({a.sphere.id, a.sphere.body, x.half, {}},
                            {b.sphere.id, b.sphere.body, y.half, {}}, left);
        if (!z)
          continue;
        t = z->time / left;
        h.normal = z->normal;
      }
      if (t == 0) {
        auto exact = collision(a, x, b, y);
        if (exact.depth > 0)
          h = exact;
      }
      auto sa = contact::surface(s.options, a.sphere.id),
           sb = contact::surface(s.options, b.sphere.id);
      if (sa.trigger || sb.trigger) {
        through.push_back({t, {i, j}});
        continue;
      }
      if (t >= best || t > 1 ||
          (h.depth <= s.options.contact.slop + 1e-10 &&
           dot(vb - va, h.normal) >= -1e-10))
        continue;
      best = t;
      pair = {i, j};
      hit = h;
    }
    for (auto [t, p] : through)
      if (t <= std::min(best, 1.))
        seen.emplace(v[p.first].sphere.id, v[p.second].sphere.id);
    if (best > 1) {
      move(left);
      break;
    }
    require(s.last.impacts < cfg.solver.budget);
    ++s.last.impacts;
    double h = best * left;
    move(h);
    left = std::max(0., left - h);
    auto &a = v[pair.first], &b = v[pair.second];
    std::map<Key, Impulse> scratch;
    respond(a, b, hit, cfg, s, scratch, false);
    cache.touch(a.sphere.id, b.sphere.id);
  }
  cache.end();
  updateSensors(s, seen);
  s.last.continuous = 1;
  s.last.substeps = 1;
}
