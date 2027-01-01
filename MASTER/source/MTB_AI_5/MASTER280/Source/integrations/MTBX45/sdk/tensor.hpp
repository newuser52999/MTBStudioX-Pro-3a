#pragma once
#include "rotational.hpp"
namespace mtbx::core {
// Symmetric positive definite inverse inertia in body coordinates.
struct InverseTensor {
  double xx{1}, yy{1}, zz{1}, xy{}, xz{}, yz{};
};
inline Vec tensor_cross(Vec a, Vec b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline Vec tensor_rotate(Quaternion q, Vec v) {
  Vec u{q.x, q.y, q.z};
  auto t = tensor_cross(u, v);
  t = {2 * t.x, 2 * t.y, 2 * t.z};
  auto s = tensor_cross(u, t);
  return {v.x + q.w * t.x + s.x, v.y + q.w * t.y + s.y, v.z + q.w * t.z + s.z};
}
struct InertiaFactor {
  double a, b, c, d, e, f;
  explicit InertiaFactor(InverseTensor m) {
    if (!finite({m.xx, m.yy, m.zz}) || !finite({m.xy, m.xz, m.yz}) ||
        m.xx <= 0 || m.yy <= 0 || m.zz <= 0)
      throw std::invalid_argument("invalid tensor");
    // Cholesky factors in physical units. Each column is divided by its own
    // pivot.
    a = std::sqrt(m.xx);
    b = m.xy / a;
    c = m.xz / a;
    // A rounded sqrt and division can create a small positive pivot
    // for an exactly singular block. Compare each pivot in its own units.
    constexpr double margin = 32 * 0x1p-52;
    const double d2 = std::fma(-b, b, m.yy);
    if (!(d2 > margin * m.yy))
      throw std::invalid_argument("tensor pivot");
    d = std::sqrt(d2);
    e = std::fma(-b, c, m.yz) / d;
    const double f2 = std::fma(-e, e, std::fma(-c, c, m.zz));
    if (!(f2 > margin * m.zz))
      throw std::invalid_argument("nonpositive tensor");
    f = std::sqrt(f2);
  }
  Vec solve(Vec w) const {
    Vec y{w.x / a, 0, 0};
    y.y = std::fma(-b, y.x, w.y) / d;
    y.z = std::fma(-e, y.y, std::fma(-c, y.x, w.z)) / f;
    Vec l{0, 0, y.z / f};
    l.y = std::fma(-e, l.z, y.y) / d;
    l.x = std::fma(-c, l.z, std::fma(-b, l.y, y.x)) / a;
    if (!finite(l))
      throw std::overflow_error("tensor solve");
    return l;
  }
};
inline Vec inverse_inertia_world(InverseTensor m, Quaternion q, Vec v) {
  if (!finite(v))
    throw std::invalid_argument("invalid tensor input");
  (void)InertiaFactor{m};
  q = normalized_rotation(q);
  auto l = tensor_rotate({q.w, -q.x, -q.y, -q.z}, v);
  Vec r = tensor_rotate(q, {m.xx * l.x + m.xy * l.y + m.xz * l.z,
                            m.xy * l.x + m.yy * l.y + m.yz * l.z,
                            m.xz * l.x + m.yz * l.y + m.zz * l.z});
  if (!finite(r))
    throw std::overflow_error("tensor overflow");
  return r;
}
inline void contact_impulse(Body &b, AngularBody &a, InverseTensor m,
                            Vec offset, Vec impulse) {
  if (!finite(b.velocity) || !finite(a.velocity) || !finite(offset) ||
      !finite(impulse) || !std::isfinite(b.inverseMass) || b.inverseMass < 0)
    throw std::invalid_argument("invalid impulse");
  auto dw =
      inverse_inertia_world(m, a.orientation, tensor_cross(offset, impulse));
  if (b.inverseMass == 0)
    return;
  Vec v{b.velocity.x + impulse.x * b.inverseMass,
        b.velocity.y + impulse.y * b.inverseMass,
        b.velocity.z + impulse.z * b.inverseMass};
  Vec w{a.velocity.x + dw.x, a.velocity.y + dw.y, a.velocity.z + dw.z};
  if (!finite(v) || !finite(w))
    throw std::overflow_error("impulse overflow");
  b.velocity = v;
  a.velocity = w;
}
} // namespace mtbx::core
