// © 2026 MTBSTUDIOX
#pragma once
#include "contact.hpp"
namespace mtb::physics45::advanced::contact {
// Continuous query against prescribed constant translation and angular
// velocity. The bound is relative linear speed plus maximum peripheral speed.
// Report convergence failure distinctly from a miss.
inline std::optional<CastHit>
rotation_cast(V start, V travel, double radius, const Body &target,
              const Collider &shape, double seconds, double tolerance = 1e-10) {
  check(finite(start) && finite(travel) && radius > 0 &&
        std::isfinite(radius) && seconds > 0 && seconds <= .1 &&
        tolerance > 0 && tolerance <= 1.e-4);
  check(shape.shape == Shape::Capsule || shape.shape == Shape::OrientedBox);
  check(finite(shape.half) &&
        std::min({shape.half.x, shape.half.y, shape.half.z}) > 0 &&
        shape.segment >= 0 && std::isfinite(shape.segment) &&
        target.sphere.radius > 0 && std::isfinite(target.sphere.radius));
  V shift = target.sphere.body.velocity * seconds;
  const double reach =
      shape.shape == Shape::Capsule ? shape.segment : norm(shape.half);
  const double speed =
      norm(travel - shift) + norm(target.angular.velocity) * seconds * reach;
  check(std::isfinite(speed) && finite(pos(target)) &&
        finite(target.angular.velocity));
  double t = 0;
  for (unsigned step = 0; step < 192; step++) {
    Body b = target;
    b.sphere.body.position = pos(target) + shift * t;
    b.angular.inverseInertia = 1;
    if (t > 0)
      sdkcore::step_angular(b.angular, {}, t * seconds);
    V center = start + travel * t;
    V p = rotate(b, center - pos(b), true), q{};
    auto h = shape.half;
    double offset = radius;
    if (shape.shape == Shape::Capsule) {
      q.y = std::clamp(p.y, -shape.segment, shape.segment);
      offset += target.sphere.radius;
    } else
      q = {std::clamp(p.x, -h.x, h.x), std::clamp(p.y, -h.y, h.y),
           std::clamp(p.z, -h.z, h.z)};
    double distance = norm(p - q), gap = distance - offset;
    if (gap <= tolerance) {
      auto n = rotate(b, distance > 0 ? unit(p - q) : V{1, 0, 0});
      return CastHit{t, n, center - n * radius, target.sphere.id};
    }
    if (speed == 0 || gap > speed * (1 - t) + tolerance)
      return {};
    double next = std::min(1., t + gap / speed);
    if (next <= t)
      break;
    t = next;
  }
  throw std::runtime_error("rotational sweep convergence limit");
}
} // namespace mtb::physics45::advanced::contact
