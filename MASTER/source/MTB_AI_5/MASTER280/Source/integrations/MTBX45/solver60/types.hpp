// © 2026 MTBSTUDIOX
#pragma once
#include "backend.hpp"
#include <map>
#include <set>
#include <tuple>
namespace mtb::physics45::advanced {
using V = ::mtbx::core::Vec;
using Id = std::uint64_t;
enum class Shape { Sphere, Box, Capsule, OrientedBox, Hull, Mesh, Compound };
struct Part {
  Shape shape = Shape::Sphere;
  V offset{}, half{.5, .5, .5};
  double radius = .5, segment = .5;
};
enum class Broad { Sweep, Tree, Grid };
struct Surface {
  unsigned layer = 1, mask = ~0u;
  bool trigger = false;
  double friction = -1, restitution = -1;
};
struct CollisionOptions {
  bool enabled = false;
  Broad broad = Broad::Sweep;
  double cell = 2, slop = 1e-7, correction = .85;
  unsigned passes = 1;
  std::map<Id, Surface> surfaces;
};
struct Collider {
  Shape shape = Shape::Sphere;
  V half{.5, .5, .5};
  // Capsule axis is local Y. Radius comes from the existing sphere body.
  double segment = .5;
  std::vector<V> vertices;
  std::vector<Part> parts;
};
enum class JointKind { Distance, Rope, Spring, Motor, Ball };
struct Joint {
  Id a = 0, b = 0;
  JointKind kind = JointKind::Distance;
  double rest = 1, compliance = 0, damping = 0;
  V axis{0, 1, 0};
  double speed = 0, maxTorque = 0;
  V anchorA{}, anchorB{};
};
enum class Mechanism {
  Fixed,
  Hinge,
  Slider,
  Socket,
  SixAxis,
  Suspension,
  Gear,
  Pulley,
  ConeTwist
};
struct Link {
  Id a{}, b{};
  Mechanism kind = Mechanism::Socket;
  V anchorA{}, anchorB{}, axis{1, 0, 0}, axisB{1, 0, 0}, guideA{}, guideB{};
  ::mtbx::core::Quaternion reference{};
  V linearLow{}, linearHigh{}, angularLow{}, angularHigh{};
  double lower = -3.141592653589793, upper = 3.141592653589793, cone = 1.57;
  double ratio = 1, rest = 0, stiffness = 0, damping = 0, speed = 0, drive = 0;
  double breakForce = 0, breakTorque = 0, yieldFraction = 1, fatigueRate = 0;
};
struct Field {
  V torque{}, force{}, point{}, flow{}, buoyancyCenter{};
  double drag{}, angularDrag{}, fluidDensity{}, submergedVolume{};
};
struct Dynamics {
  bool enabled = false;
  double bias = .22;
  unsigned iterations = 0;
  bool midpoint = false;
  std::vector<Link> links;
  std::map<Id, Field> fields;
};
struct Setup {
  std::map<Id, Collider> shapes;
  std::vector<Joint> joints;
  unsigned maxSubsteps = 16, sleepTicks = 60;
  double sleepSpeed = 1e-4, warm = .75;
  CollisionOptions contact;
  Dynamics dynamics;
};
struct Diagnostics {
  unsigned substeps = 0, islands = 0, asleep = 0, warmPoints = 0, points = 0,
           continuous = 0, rows = 0, networkSteps = 0, networkFallbacks = 0,
           candidates = 0, gridFallback = 0, impacts = 0, refreshed = 0,
           entered = 0, stayed = 0, exited = 0, rigidRows = 0, fractures = 0,
           rigidSweeps = 0;
  double peakForce = 0, peakTorque = 0;
};
using Key = std::tuple<Id, Id, Id>;
struct Impulse {
  V direction;
  double normal;
  V tangent{}, localA{}, localB{};
};
struct State {
  Setup options;
  std::map<Key, Impulse> impulses;
  std::map<Id, unsigned> quiet;
  Diagnostics last;
  std::map<unsigned, double> damage;
  std::set<std::pair<Id, Id>> sensors;
};
struct Hit {
  V normal{};
  double depth = 0;
  V point{};
  bool located = false;
};
} // namespace mtb::physics45::advanced
