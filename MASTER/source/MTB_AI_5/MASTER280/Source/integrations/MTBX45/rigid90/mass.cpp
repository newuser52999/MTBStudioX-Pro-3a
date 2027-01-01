// © 2026 MTBSTUDIOX
#include "contact.hpp"
#include "gyro.hpp"
#include "rigid.hpp"
#include <numbers>
namespace mtb::physics45::advanced::rigid {
using contact::check;
using sdkcore::precise::Sum;
namespace {
struct Element {
  double kg;
  V centre, diagonal;
};
Element element(const Part &p, double d) {
  constexpr double pi = std::numbers::pi;
  check(finite(p.offset) && norm(p.offset) < 1e8);
  auto h = p.half;
  if (p.shape == Shape::OrientedBox || p.shape == Shape::Box) {
    check(finite(h) && std::min({h.x, h.y, h.z}) > 0);
    double m = 8 * d * h.x * h.y * h.z;
    return {
        m, p.offset,
        V{h.y * h.y + h.z * h.z, h.x * h.x + h.z * h.z, h.x * h.x + h.y * h.y} *
            (m / 3)};
  }
  check(p.shape == Shape::Sphere || p.shape == Shape::Capsule);
  double r = p.radius, l = p.shape == Shape::Sphere ? 0 : p.segment;
  check(r > 0 && l >= 0 && std::isfinite(r + l));
  double cap = 4. / 3 * pi * d * r * r * r, tube = 2 * l * pi * r * r * d;
  double y = (cap * .4 + tube * .5) * r * r;
  double x = cap * (.4 * r * r + l * l + .75 * l * r) +
             tube * (.25 * r * r + l * l / 3);
  return {cap + tube, p.offset, {x, y, x}};
}
} // namespace
Mass properties(const Collider &g, double r, double density) {
  check(density > 0 && std::isfinite(density));
  std::vector<Element> parts;
  if (g.shape == Shape::Compound) {
    check(!g.parts.empty() && g.parts.size() <= 32);
    for (auto &a : g.parts)
      parts.push_back(element(a, density));
  } else
    parts.push_back(element({g.shape, {}, g.half, r, g.segment}, density));
  Sum mass, x, y, z;
  for (auto p : parts) {
    mass.add(p.kg);
    x.product(p.kg, p.centre.x);
    y.product(p.kg, p.centre.y);
    z.product(p.kg, p.centre.z);
  }
  double kg = mass.value();
  check(kg > 0 && std::isfinite(kg) && std::isfinite(1 / kg));
  V center{x.value() / kg, y.value() / kg, z.value() / kg};
  Sum xx, yy, zz, xy, xz, yz;
  for (auto p : parts) {
    auto u = p.centre - center;
    xx.add(p.diagonal.x);
    xx.product(p.kg, u.y * u.y + u.z * u.z);
    yy.add(p.diagonal.y);
    yy.product(p.kg, u.x * u.x + u.z * u.z);
    zz.add(p.diagonal.z);
    zz.product(p.kg, u.x * u.x + u.y * u.y);
    xy.product(-p.kg, u.x * u.y);
    xz.product(-p.kg, u.x * u.z);
    yz.product(-p.kg, u.y * u.z);
  }
  sdkcore::InertiaFactor f(
      {xx.value(), yy.value(), zz.value(), xy.value(), xz.value(), yz.value()});
  auto a = f.solve({1, 0, 0}), b = f.solve({0, 1, 0}), c = f.solve({0, 0, 1});
  sdkcore::InverseTensor inv{a.x, b.y, c.z, a.y, a.z, b.z};
  (void)sdkcore::InertiaFactor(inv);
  return {kg, center, inv};
}
void assign(Body &b, Collider &g, double density) {
  auto m = properties(g, b.sphere.radius, density);
  auto z = b;
  V delta = rotate(b, m.centre);
  z.sphere.body.position = pos(b) + delta;
  z.sphere.body.velocity =
      b.sphere.body.velocity + cross(b.angular.velocity, delta);
  z.sphere.body.inverseMass = 1 / m.kg;
  z.inertia = m.inverse;
  z.angular.inverseInertia = (m.inverse.xx + m.inverse.yy + m.inverse.zz) / 3;
  check(finite(pos(z)) && finite(z.sphere.body.velocity) &&
        std::isfinite(z.angular.inverseInertia));
  for (auto &p : g.parts)
    p.offset = p.offset - m.centre;
  b = z;
}
void applyFields(State &s, Scene &v, const Config &c, double dt) {
  auto &f = s.options.dynamics.fields;
  if (f.empty())
    return;
  for (auto &b : v) {
    auto it = f.find(b.sphere.id);
    if (it == f.end())
      continue;
    auto &a = it->second;
    auto &x = b.sphere.body;
    V lift = c.gravity * (-a.fluidDensity * a.submergedVolume);
    V torque = a.torque + cross(rotate(b, a.point), a.force) +
               cross(rotate(b, a.buoyancyCenter), lift);
    double decay = -std::expm1(-dt * a.drag);
    double integral = a.drag == 0 ? dt : decay / a.drag;
    x.velocity = x.velocity + (a.flow - x.velocity) * decay +
                 (a.force + lift) * (integral * x.inverseMass);
    if (c.solver.backend != Mode::V1 &&
        contact::collider(s.options, b.sphere.id).shape != Shape::Box) {
      double w = -std::expm1(-dt * a.angularDrag);
      V accel = sdkcore::inverse_inertia_world(b.inertia, b.angular.orientation,
                                               torque);
      b.angular.velocity =
          b.angular.velocity * (1 - w) +
          accel * (a.angularDrag == 0 ? dt : w / a.angularDrag);
    }
    check(finite(x.velocity) && finite(b.angular.velocity));
  }
}
void drift(Body &b, double h, bool midpoint) {
  if (!midpoint) {
    sdkcore::step_gyro(b.angular, b.inertia, {}, h);
    return;
  }
  // Predict the midpoint frame using the conserved world angular momentum.
  auto &w = b.angular;
  V L = rotate(
      b, sdkcore::InertiaFactor(b.inertia).solve(rotate(b, w.velocity, true)));
  auto trial = w;
  trial.inverseInertia = 1;
  sdkcore::step_angular(trial, {}, .5 * h);
  auto next = w;
  next.inverseInertia = 1;
  next.velocity =
      sdkcore::inverse_inertia_world(b.inertia, trial.orientation, L);
  sdkcore::step_angular(next, {}, h);
  next.velocity =
      sdkcore::inverse_inertia_world(b.inertia, next.orientation, L);
  next.inverseInertia = w.inverseInertia;
  w = next;
}
} // namespace mtb::physics45::advanced::rigid
