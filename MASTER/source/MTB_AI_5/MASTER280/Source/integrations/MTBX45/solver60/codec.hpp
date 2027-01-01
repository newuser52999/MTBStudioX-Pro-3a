#pragma once
namespace mtb::physics45::advanced {
template <class Writer> void encode(Writer &w, const State &s) {
  auto &o = s.options;
  auto &ext = o.contact;
  auto &d = o.dynamics;
  w.put(d.enabled ? 3 : (ext.enabled ? 2 : 1));
  if (d.enabled) {
    w.put(ext.enabled);
    w.real(d.bias);
    w.put(d.iterations);
    w.put(d.midpoint);
    w.put(d.fields.size());
    for (auto &[id, f] : d.fields) {
      w.put(id);
      for (auto v : {f.torque, f.force, f.point, f.flow, f.buoyancyCenter})
        w.vec(v);
      for (auto x : {f.drag, f.angularDrag, f.fluidDensity, f.submergedVolume})
        w.real(x);
    }
    w.put(d.links.size());
    for (auto &j : d.links) {
      w.put(j.a);
      w.put(j.b);
      w.put(unsigned(j.kind));
      for (auto v : {j.anchorA, j.anchorB, j.axis, j.axisB, j.guideA, j.guideB,
                     j.linearLow, j.linearHigh, j.angularLow, j.angularHigh})
        w.vec(v);
      for (auto x : {j.reference.w, j.reference.x, j.reference.y, j.reference.z,
                     j.lower, j.upper, j.cone, j.ratio, j.rest, j.stiffness,
                     j.damping, j.speed, j.drive, j.breakForce, j.breakTorque,
                     j.yieldFraction, j.fatigueRate})
        w.real(x);
    }
    w.put(s.damage.size());
    for (auto [i, x] : s.damage) {
      w.put(i);
      w.real(x);
    }
  }
  if (ext.enabled) {
    w.put(unsigned(ext.broad));
    w.real(ext.cell);
    w.real(ext.slop);
    w.real(ext.correction);
    w.put(ext.passes);
    w.put(ext.surfaces.size());
    for (auto &[id, r] : ext.surfaces) {
      w.put(id);
      w.put(r.layer);
      w.put(r.mask);
      w.put(r.trigger);
      w.real(r.friction);
      w.real(r.restitution);
    }
    w.put(s.sensors.size());
    for (auto [a, b] : s.sensors) {
      w.put(a);
      w.put(b);
    }
  }
  w.put(o.maxSubsteps);
  w.put(o.sleepTicks);
  w.real(o.sleepSpeed);
  w.real(o.warm);
  w.put(o.shapes.size());
  for (auto &[id, g] : o.shapes) {
    w.put(id);
    w.put(unsigned(g.shape));
    w.vec(g.half);
    w.real(g.segment);
    w.put(g.vertices.size());
    for (auto v : g.vertices)
      w.vec(v);
    if (ext.enabled) {
      w.put(g.parts.size());
      for (auto &p : g.parts) {
        w.put(unsigned(p.shape));
        w.vec(p.offset);
        w.vec(p.half);
        w.real(p.radius);
        w.real(p.segment);
      }
    }
  }
  w.put(o.joints.size());
  for (auto &j : o.joints) {
    w.put(j.a);
    w.put(j.b);
    w.put(unsigned(j.kind));
    w.real(j.rest);
    w.real(j.compliance);
    w.real(j.damping);
    w.vec(j.axis);
    w.real(j.speed);
    w.real(j.maxTorque);
    w.vec(j.anchorA);
    w.vec(j.anchorB);
  }
  w.put(s.impulses.size());
  for (auto &[key, f] : s.impulses) {
    auto [a, b, k] = key;
    w.put(a);
    w.put(b);
    w.put(k);
    w.vec(f.direction);
    w.real(f.normal);
    w.vec(f.tangent);
    if (ext.enabled) {
      w.vec(f.localA);
      w.vec(f.localB);
    }
  }
  w.put(s.quiet.size());
  for (auto [id, t] : s.quiet) {
    w.put(id);
    w.put(t);
  }
}
template <class Reader> State decode(Reader &r) {
  auto require = [](bool b) {
    if (!b)
      throw std::invalid_argument("invalid solver state");
  };
  auto count = [&](unsigned limit) {
    auto n = r.readSmallUnsigned();
    require(n <= limit);
    return n;
  };
  auto version = r.get();
  require(version >= 1 && version <= 3);
  State s;
  auto &o = s.options;
  auto &ext = o.contact;
  ext.enabled = version == 2;
  if (version == 3) {
    ext.enabled = count(1);
    auto &d = o.dynamics;
    d.enabled = true;
    d.bias = r.real();
    d.iterations = count(64);
    d.midpoint = count(1);
    for (auto n = count(Runtime::max_bodies); n; --n) {
      auto id = r.get();
      Field f;
      for (auto x : {&f.torque, &f.force, &f.point, &f.flow, &f.buoyancyCenter})
        *x = r.vec();
      for (auto x :
           {&f.drag, &f.angularDrag, &f.fluidDensity, &f.submergedVolume})
        *x = r.real();
      require(d.fields.emplace(id, f).second);
    }
    for (auto n = count(2048); n; --n) {
      Link j;
      j.a = r.get();
      j.b = r.get();
      j.kind = Mechanism(count(8));
      for (auto x :
           {&j.anchorA, &j.anchorB, &j.axis, &j.axisB, &j.guideA, &j.guideB,
            &j.linearLow, &j.linearHigh, &j.angularLow, &j.angularHigh})
        *x = r.vec();
      for (auto x :
           {&j.reference.w, &j.reference.x, &j.reference.y, &j.reference.z,
            &j.lower, &j.upper, &j.cone, &j.ratio, &j.rest, &j.stiffness,
            &j.damping, &j.speed, &j.drive, &j.breakForce, &j.breakTorque,
            &j.yieldFraction, &j.fatigueRate})
        *x = r.real();
      d.links.push_back(j);
    }
    for (auto n = count(2048); n; --n) {
      auto k = r.readSmallUnsigned();
      auto x = r.real();
      require(s.damage.emplace(k, x).second);
    }
  }
  if (ext.enabled) {
    ext.broad = Broad(count(2));
    ext.cell = r.real();
    ext.slop = r.real();
    ext.correction = r.real();
    ext.passes = count(8);
    for (auto i = count(Runtime::max_bodies); i; --i) {
      auto id = r.get();
      Surface z;
      auto layer = r.get(), mask = r.get();
      require(layer <= 0xffffffffULL && mask <= 0xffffffffULL);
      z.layer = unsigned(layer);
      z.mask = unsigned(mask);
      z.trigger = bool(count(1));
      z.friction = r.real();
      z.restitution = r.real();
      require(ext.surfaces.emplace(id, z).second);
    }
    for (auto i = count(32768); i; --i) {
      auto a = r.get();
      auto b = r.get();
      require(s.sensors.emplace(a, b).second);
    }
  }
  unsigned remaining = 196608;
  o.maxSubsteps = r.readSmallUnsigned();
  o.sleepTicks = r.readSmallUnsigned();
  o.sleepSpeed = r.real();
  o.warm = r.real();
  for (auto i = count(Runtime::max_bodies); i; --i) {
    auto id = r.get();
    Collider g;
    g.shape = Shape(count(ext.enabled ? 6 : 4));
    g.half = r.vec();
    g.segment = r.real();
    auto size = count(g.shape == Shape::Mesh ? 49152 : 64);
    require(size <= remaining);
    remaining -= size;
    for (auto n = size; n; --n)
      g.vertices.push_back(r.vec());
    if (ext.enabled)
      for (auto n = count(32); n; --n) {
        Part p;
        p.shape = Shape(count(3));
        p.offset = r.vec();
        p.half = r.vec();
        p.radius = r.real();
        p.segment = r.real();
        g.parts.push_back(p);
      }
    require(o.shapes.emplace(id, std::move(g)).second);
  }
  for (auto n = count(4096); n; --n) {
    Joint j;
    j.a = r.get();
    j.b = r.get();
    j.kind = JointKind(count(4));
    j.rest = r.real();
    j.compliance = r.real();
    j.damping = r.real();
    j.axis = r.vec();
    j.speed = r.real();
    j.maxTorque = r.real();
    j.anchorA = r.vec();
    j.anchorB = r.vec();
    o.joints.push_back(j);
  }
  for (auto n = count(32768); n; --n) {
    Key k{r.get(), r.get(), r.get()};
    Impulse f{r.vec(), r.real(), r.vec()};
    if (ext.enabled) {
      f.localA = r.vec();
      f.localB = r.vec();
    }
    require(s.impulses.emplace(k, f).second);
  }
  for (auto n = count(Runtime::max_bodies); n; --n) {
    auto id = r.get();
    auto t = r.readSmallUnsigned();
    require(s.quiet.emplace(id, t).second);
  }
  require(r.v.empty());
  return s;
}
} // namespace mtb::physics45::advanced
