// Procedural 3D modelling: primitives, noise terrain, signed-distance CSG; OBJ and STL.
#pragma once
#include "core.hpp"
#include "../source/MTB_AI_5/MASTER280/Source/WindowsNext/Source/Core/floating_origin.hpp"
#include <cmath>
#include <vector>

namespace mtb {
struct V3 {
    float x = 0, y = 0, z = 0;
    V3 operator+(V3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(V3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(V3 o) const { return {x * o.x, y * o.y, z * o.z}; }
    V3 operator*(float s) const { return {x * s, y * s, z * s}; }
    float operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
};
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 normalize(V3 a) { float l = length(a); return l > 0 ? a * (1 / l) : a; }

struct Tri { int a, b, c; };
struct Mesh {
    std::vector<V3> v;
    std::vector<Tri> t;
};

// name: box, sphere, cylinder, torus, terrain, blob (smooth union), carved (box minus sphere)
Mesh makeShape(const std::string& name, int detail, uint32_t seed);
// Polygonises f(p) < 0 inside [-bound, bound]^3 with marching tetrahedra (watertight).
Mesh polygonise(const std::function<float(V3)>& f, float bound, int cells);
bool isWatertight(const Mesh& m);
void saveMesh(const std::string& path, const Mesh& m); // .obj or .stl
Mesh loadObj(const std::string& path);
// Coordinates and origin must use the same units. Retain the origin with the
// instance. Mesh vertices and saved OBJ files are local to this origin.
using WorldPoint = world::Point;
V3 relativePosition(WorldPoint point, WorldPoint origin);
Mesh loadObjRelative(const std::string& path, WorldPoint origin);
float fbm(float x, float y, uint32_t seed, int octaves);
} // namespace mtb
