#pragma once
#include "precision70.hpp"
namespace mtbx::core {
struct Quaternion {
  double w{1}, x{}, y{}, z{};
};
inline Quaternion normalized_rotation(Quaternion q) {
  double m =
      std::max({std::abs(q.w), std::abs(q.x), std::abs(q.y), std::abs(q.z)});
  if (!(m > 0 && std::isfinite(m)))
    throw std::invalid_argument("orientation scale");
  q = {q.w / m, q.x / m, q.y / m, q.z / m};
  double n = std::sqrt((q.w * q.w + q.x * q.x) + (q.y * q.y + q.z * q.z));
  if (!std::isfinite(n))
    throw std::invalid_argument("orientation");
  return {q.w / n, q.x / n, q.y / n, q.z / n};
}
struct AngularBody {
  Quaternion orientation;
  Vec velocity;
  double inverseInertia{1};
};
// Isotropic inertia, world-space torque and angular velocity.
inline void step_angular(AngularBody &b, Vec torque, double dt) {
  auto q = normalized_rotation(b.orientation);
  if (!finite(b.velocity) || !finite(torque) || !std::isfinite(dt) || dt <= 0 ||
      dt > 0.1 || !std::isfinite(b.inverseInertia) || b.inverseInertia < 0)
    throw std::invalid_argument("invalid angular input");
  if (b.inverseInertia == 0)
    return;
  AngularBody n = b;
  n.velocity = {b.velocity.x + torque.x * b.inverseInertia * dt,
                b.velocity.y + torque.y * b.inverseInertia * dt,
                b.velocity.z + torque.z * b.inverseInertia * dt};
  double speed = std::hypot(n.velocity.x, n.velocity.y, n.velocity.z);
  if (!std::isfinite(speed))
    throw std::overflow_error("angular overflow");
  double a = speed * dt / 2, c = std::cos(a);
  double k = a < 1.e-3 ? dt * .5 * precise::sinc(a) : std::sin(a) / speed;
  Vec v{n.velocity.x * k, n.velocity.y * k, n.velocity.z * k};
  Quaternion r{c * q.w - v.x * q.x - v.y * q.y - v.z * q.z,
               c * q.x + v.x * q.w + v.y * q.z - v.z * q.y,
               c * q.y - v.x * q.z + v.y * q.w + v.z * q.x,
               c * q.z + v.x * q.y - v.y * q.x + v.z * q.w};
  n.orientation = normalized_rotation(r);
  b = n;
}
} // namespace mtbx::core
