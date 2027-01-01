#include <array>
#include "mesh.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <unordered_map>

namespace mtb {
namespace {
float hashNoise(int x, int y, uint32_t seed) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFFFF) / float(0xFFFFFF);
}
float valueNoise(float x, float y, uint32_t seed) {
    int xi = int(std::floor(x)), yi = int(std::floor(y));
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = hashNoise(xi, yi, seed), b = hashNoise(xi + 1, yi, seed);
    float c = hashNoise(xi, yi + 1, seed), d = hashNoise(xi + 1, yi + 1, seed);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}

// Grid of (nu x nv) rings; wrapping makes closed surfaces.
Mesh torus(int nu, int nv) {
    Mesh m;
    for (int i = 0; i < nu; ++i)
        for (int j = 0; j < nv; ++j) {
            float u = 2 * PI * i / nu, v = 2 * PI * j / nv;
            float r = 1.0f + 0.35f * std::cos(v);
            m.v.push_back({r * std::cos(u), 0.35f * std::sin(v), r * std::sin(u)});
        }
    for (int i = 0; i < nu; ++i)
        for (int j = 0; j < nv; ++j) {
            int a = i * nv + j, b = ((i + 1) % nu) * nv + j;
            int c = ((i + 1) % nu) * nv + (j + 1) % nv, d = i * nv + (j + 1) % nv;
            m.t.push_back({a, c, b}); m.t.push_back({a, d, c});
        }
    return m;
}

// Surface of revolution from a bottom pole, a list of (radius, height) rings and a top pole.
Mesh revolve(const std::vector<std::pair<float, float>>& rings, float bottom, float top, int n) {
    Mesh m;
    for (auto& r : rings)
        for (int i = 0; i < n; ++i) {
            float a = 2 * PI * i / n;
            m.v.push_back({r.first * std::cos(a), r.second, r.first * std::sin(a)});
        }
    int south = int(m.v.size()); m.v.push_back({0, bottom, 0});
    int north = int(m.v.size()); m.v.push_back({0, top, 0});
    int last = int(rings.size()) - 1;
    for (int i = 0; i < n; ++i) {
        int j = (i + 1) % n;
        m.t.push_back({south, i, j});
        for (int r = 0; r < last; ++r) {
            int a = r * n + i, b = r * n + j, c = (r + 1) * n + j, d = (r + 1) * n + i;
            m.t.push_back({a, c, b}); m.t.push_back({a, d, c});
        }
        m.t.push_back({north, last * n + j, last * n + i});
    }
    return m;
}

Mesh box() {
    Mesh m;
    for (int i = 0; i < 8; ++i) m.v.push_back({i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, i & 4 ? 1.f : -1.f});
    int q[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
    for (auto& f : q) { m.t.push_back({f[0], f[1], f[2]}); m.t.push_back({f[0], f[2], f[3]}); }
    return m;
}

Mesh terrain(int n, uint32_t seed) {
    Mesh m;
    for (int j = 0; j <= n; ++j)
        for (int i = 0; i <= n; ++i) {
            float x = 8.f * i / n - 4, z = 8.f * j / n - 4;
            m.v.push_back({x, 1.8f * fbm(x * 0.6f + 9, z * 0.6f + 9, seed, 6) - 0.9f, z});
        }
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            int a = j * (n + 1) + i;
            m.t.push_back({a, a + n + 1, a + n + 2}); m.t.push_back({a, a + n + 2, a + 1});
        }
    return m;
}
} // namespace

float fbm(float x, float y, uint32_t seed, int octaves) {
    float sum = 0, amp = 0.5f, norm = 0;
    for (int o = 0; o < octaves; ++o) {
        sum += amp * valueNoise(x, y, seed + o);
        norm += amp; amp *= 0.5f; x *= 2; y *= 2;
    }
    return sum / norm;
}

Mesh polygonise(const std::function<float(V3)>& f, float bound, int n) {
    if (n < 2 || n > 256) fail("detail must be 2..256");
    int s = n + 1;
    float step = 2 * bound / n;
    std::vector<float> val(size_t(s) * s * s);
    // The Cartesian lattice is separable. Store each axis coordinate once
    // instead of retaining three floats at every sampled point. Reconstruct
    // positions with the same float operations used by the original grid.
    std::vector<float> axis(s);
    for (int i = 0; i < s; ++i) axis[i] = -bound + i * step;
    parallelFor(s, [&](int b, int e) {
        for (int z = b; z < e; ++z)
            for (int y = 0; y < s; ++y)
                for (int x = 0; x < s; ++x) {
                    size_t i = (size_t(z) * s + y) * s + x;
                    val[i] = f({axis[x], axis[y], axis[z]});
                    if (val[i] == 0) val[i] = 1e-7f;
                }
    });
    Mesh m;
    // Every tetrahedral edge has one of seven positive lattice offsets.
    // Only the current and next z planes can be referenced by this sweep.
    // A rolling cache preserves first-use numbering without a global hash map.
    const size_t plane = size_t(s) * s;
    using EdgeSlots = std::array<int, 7>;
    EdgeSlots empty; empty.fill(-1);
    std::vector<EdgeSlots> slots[2];
    static const int tets[6][4] = {{0,5,1,6},{0,1,2,6},{0,2,3,6},{0,3,7,6},{0,7,4,6},{0,4,5,6}};
    static const int corner[8][3] = {{0,0,0},{1,0,0},{1,1,0},{0,1,0},{0,0,1},{1,0,1},{1,1,1},{0,1,1}};
    // The corner offsets are invariant across the entire lattice.
    const size_t offsets[8] = {0, 1, size_t(s) + 1, size_t(s),
        plane, plane + 1, plane + size_t(s) + 1, plane + size_t(s)};
    for (int z = 0; z < n; ++z) {
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const size_t base = size_t(z) * plane + size_t(y) * s + x;
                size_t id[8];
                unsigned mask = 0;
                for (int k = 0; k < 8; ++k) {
                    id[k] = base + offsets[k];
                    if (val[id[k]] < 0) mask |= 1u << k;
                }
                // No tetrahedron in a uniformly signed cube can cross the
                // surface. Materialize the eight positions only on crossings.
                if (!mask || mask == 255u) continue;
                if (slots[0].empty()) {
                    slots[0].assign(plane, empty);
                    slots[1].assign(plane, empty);
                }
                V3 pos[8];
                for (int k = 0; k < 8; ++k)
                    pos[k] = {axis[x + corner[k][0]], axis[y + corner[k][1]], axis[z + corner[k][2]]};
                for (auto& tet : tets) {
                    int in[4], out[4]; int ni = 0, no = 0;
                    for (int k : tet) {
                        if (mask & (1u << k)) in[ni++] = k; else out[no++] = k;
                    }
                    if (!ni || !no) continue;
                    V3 ci, co;
                    for (int k = 0; k < ni; ++k) ci = ci + pos[in[k]] * (1.f / ni);
                    for (int k = 0; k < no; ++k) co = co + pos[out[k]] * (1.f / no);
                    V3 outward = co - ci;
                    // Orientation is decided from lattice edge midpoints so tiny slivers stay consistent.
                    auto add = [&](std::pair<int, int> a, std::pair<int, int> b, std::pair<int, int> c) {
                        auto mid = [&](std::pair<int, int> e) { return (pos[e.first] + pos[e.second]) * 0.5f; };
                        V3 nrm = cross(mid(b) - mid(a), mid(c) - mid(a));
                        if (dot(nrm, outward) < 0) std::swap(b, c);
                        const auto index = [&](std::pair<int, int> e) {
                            int a = e.first, b = e.second;
                            if (id[a] > id[b]) std::swap(a, b);
                            static constexpr int code[8] = {0,1,3,2,4,5,7,6};
                            const int offset = code[b] - code[a] - 1;
                            const size_t xy = size_t(y + corner[a][1]) * s + x + corner[a][0];
                            int& entry = slots[(z + corner[a][2]) & 1][xy][offset];
                            if (entry >= 0) return entry;
                            const float va = val[id[a]], vb = val[id[b]];
                            const float delta = va - vb;
                            // Opposite finite endpoints may overflow their difference.
                            // A binary half-scale preserves the interpolation ratio.
                            float t = std::isinf(delta) && std::isfinite(va) && std::isfinite(vb)
                                ? (va * 0.5f) / (va * 0.5f - vb * 0.5f)
                                : va / delta;
                            m.v.push_back(pos[a] + (pos[b] - pos[a]) * t);
                            return entry = int(m.v.size()) - 1;
                        };
                        m.t.push_back({index(a), index(b), index(c)});
                    };
                    if (ni == 1) add({in[0], out[0]}, {in[0], out[1]}, {in[0], out[2]});
                    else if (no == 1) add({in[0], out[0]}, {in[1], out[0]}, {in[2], out[0]});
                    else {
                        add({in[0], out[0]}, {in[0], out[1]}, {in[1], out[1]});
                        add({in[0], out[0]}, {in[1], out[1]}, {in[1], out[0]});
                    }
                }
            }
        // The lower plane will never be referenced again.
        std::fill(slots[z & 1].begin(), slots[z & 1].end(), empty);
    }
    return m;
}

Mesh makeShape(const std::string& name, int d, uint32_t seed) {
    d = std::clamp(d, 8, 512);
    if (name == "box") return box();
    if (name == "torus") return torus(d, std::max(8, d / 2));
    if (name == "sphere") {
        std::vector<std::pair<float, float>> r;
        for (int i = 1; i < d / 2; ++i) {
            float a = -PI / 2 + PI * i / (d / 2);
            r.push_back({std::cos(a), std::sin(a)});
        }
        return revolve(r, -1, 1, d);
    }
    if (name == "cylinder") return revolve({{1.f, -1.f}, {1.f, 1.f}}, -1, 1, d);
    if (name == "terrain") return terrain(d, seed);
    int cells = std::min(d, 160);
    if (name == "blob") {
        V3 c[4];
        for (int i = 0; i < 4; ++i)
            c[i] = {1.4f * hashNoise(i, 1, seed) - 0.7f, 1.4f * hashNoise(i, 2, seed) - 0.7f, 1.4f * hashNoise(i, 3, seed) - 0.7f};
        return polygonise([&](V3 p) {
            float r = 1e9f;
            for (V3 q : c) { // polynomial smooth union
                float b = length(p - q) - 0.55f, k = 0.4f;
                float h = std::clamp(0.5f + 0.5f * (b - r) / k, 0.f, 1.f);
                r = b + (r - b) * h - k * h * (1 - h);
            }
            return r;
        }, 1.8f, cells);
    }
    if (name == "carved") {
        return polygonise([](V3 p) {
            V3 q{std::fabs(p.x) - 0.8f, std::fabs(p.y) - 0.8f, std::fabs(p.z) - 0.8f};
            float outside = length({std::max(q.x, 0.f), std::max(q.y, 0.f), std::max(q.z, 0.f)});
            float cube = outside + std::min(std::max({q.x, q.y, q.z}), 0.f);
            return std::max(cube, -(length(p) - 1.05f));
        }, 1.2f, cells);
    }
    fail("unknown shape: " + name);
}

bool isWatertight(const Mesh& m) {
    std::map<std::pair<int, int>, int> e;
    for (const Tri& t : m.t) { e[{t.a, t.b}]++; e[{t.b, t.c}]++; e[{t.c, t.a}]++; }
    for (auto& [k, n] : e) {
        auto r = e.find({k.second, k.first});
        if (n != 1 || r == e.end() || r->second != 1) return false;
    }
    return !m.t.empty();
}

void saveMesh(const std::string& path, const Mesh& m) {
    bool stl = path.size() > 4 && (path.substr(path.size() - 4) == ".stl" || path.substr(path.size() - 4) == ".STL");
    File f(path, "wb");
    if (stl) {
        char header[80] = "mtb-local";
        uint32_t n = uint32_t(m.t.size());
        f.write(header, 80); f.write(&n, 4);
        for (const Tri& t : m.t) {
            V3 a = m.v[t.a], b = m.v[t.b], c = m.v[t.c], nn = normalize(cross(b - a, c - a));
            float d[12] = {nn.x, nn.y, nn.z, a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z};
            uint16_t attr = 0;
            f.write(d, 48); f.write(&attr, 2);
        }
    } else {
        for (V3 v : m.v) std::fprintf(f.f, "v %.9g %.9g %.9g\n", v.x, v.y, v.z);
        for (const Tri& t : m.t) std::fprintf(f.f, "f %d %d %d\n", t.a + 1, t.b + 1, t.c + 1);
        if (std::ferror(f.f)) fail("write failed");
    }
}

V3 relativePosition(WorldPoint point, WorldPoint origin) {
    const auto delta=world::offset(point,origin);
    return {world::narrow(delta.x),world::narrow(delta.y),world::narrow(delta.z)};
}

Mesh loadObj(const std::string& path) {
    return loadObjRelative(path, {});
}

Mesh loadObjRelative(const std::string& path, WorldPoint origin) {
    File f(path, "rb");
    Mesh m;
    char line[4096];
    while (std::fgets(line, sizeof line, f.f)) {
        if (line[0] == 'v' && line[1] == ' ') {
            WorldPoint v;
            if (std::sscanf(line + 2, "%lf %lf %lf", &v.x, &v.y, &v.z) != 3) fail("obj: bad vertex");
            m.v.push_back(relativePosition(v, origin));
        } else if (line[0] == 'f' && line[1] == ' ') {
            std::vector<int> idx;
            const char* p = line + 2;
            while (*p) {
                char* end;
                long i = std::strtol(p, &end, 10);
                if (end == p) break;
                long n = long(m.v.size());
                i = i < 0 ? n + i : i - 1;
                if (i < 0 || i >= n) fail("obj: face index out of range");
                idx.push_back(int(i));
                p = end;
                while (*p && *p != ' ' && *p != '\t') ++p; // skip /uv/normal
            }
            for (size_t k = 2; k < idx.size(); ++k) m.t.push_back({idx[0], idx[k - 1], idx[k]});
        }
    }
    if (m.t.empty()) fail("obj: no faces in " + path);
    return m;
}
} // namespace mtb
