#pragma once
#include "tensor.hpp"
namespace mtbx::core {
// Integrate world angular momentum, then recover angular velocity from
// orientation.
inline void step_gyro(AngularBody &b, InverseTensor m, Vec torque, double dt) {
  if (!finite(torque) || !finite(b.velocity) || !std::isfinite(dt) || dt <= 0 ||
      dt > 0.1)
    throw std::invalid_argument("gyro input");
  auto q = normalized_rotation(b.orientation);
  auto w = tensor_rotate({q.w, -q.x, -q.y, -q.z}, b.velocity);
  auto l = InertiaFactor(m).solve(w);
  l = tensor_rotate(q, l);
  l = {l.x + torque.x * dt, l.y + torque.y * dt, l.z + torque.z * dt};
  if (!finite(l))
    throw std::overflow_error("angular momentum");
  auto next = b;
  next.inverseInertia = 1;
  next.velocity = inverse_inertia_world(m, q, l);
  step_angular(next, {}, dt);
  next.velocity = inverse_inertia_world(m, next.orientation, l);
  next.inverseInertia = b.inverseInertia;
  b = next;
}
} // namespace mtbx::core
