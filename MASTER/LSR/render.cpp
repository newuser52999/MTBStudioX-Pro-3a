#ifdef MTB_CAPTURE
#include <iostream>
#include <iomanip>
#include <sstream>
#include <syncstream>
#endif
#include "WindowsNext/Source/Core/lsr_path_reference.hpp"
#include "render.hpp"
#include <algorithm>
#include <numeric>

namespace mtb {
namespace {
struct Ray { V3 o, d; };
enum Kind { DIFFUSE, METAL, GLASS, LIGHT };
struct Mat { Kind kind; V3 colour; float rough = 0.2f, ior = 1.5f; };
struct Hit { float t = 1e30f; V3 n; int mat = 0; };
struct Sphere { V3 c; float r; int mat; };
struct Triangle { V3 a, e1, e2; int mat; };
struct Node { V3 lo, hi; int left = 0, first = 0, count = 0; };

struct Scene {
    std::vector<Mat> mats;
    std::vector<Sphere> spheres;
    std::vector<Triangle> tris;
    std::vector<Node> nodes;
    float floorY = 0;
    double phaseX=0, phaseZ=0;
    bool opaqueShadows = false;
    bool onlyMesh = false;

    template<class Transform>
    void add(const Mesh& m, Transform local, int mat) {
        for (const Tri& t : m.t) {
            V3 a = local(m.v[t.a]), b = local(m.v[t.b]), c = local(m.v[t.c]);
            tris.push_back({a, b - a, c - a, mat});
        }
    }

    // Bounding volume hierarchy, median split on the widest axis.
    int build(std::vector<int>& id, int first, int count, std::vector<Triangle>& out) {
        Node n;
        n.lo = {1e30f, 1e30f, 1e30f}; n.hi = {-1e30f, -1e30f, -1e30f};
        for (int i = first; i < first + count; ++i) {
            const Triangle& t = tris[id[i]];
            for (V3 p : {t.a, t.a + t.e1, t.a + t.e2}) {
                n.lo = {std::min(n.lo.x, p.x), std::min(n.lo.y, p.y), std::min(n.lo.z, p.z)};
                n.hi = {std::max(n.hi.x, p.x), std::max(n.hi.y, p.y), std::max(n.hi.z, p.z)};
            }
        }
        int me = int(nodes.size());
        nodes.push_back(n);
        if (count <= 4) {
            nodes[me].first = int(out.size()); nodes[me].count = count;
            for (int i = first; i < first + count; ++i) out.push_back(tris[id[i]]);
            return me;
        }
        V3 e = n.hi - n.lo;
        int axis = e.x > e.y && e.x > e.z ? 0 : e.y > e.z ? 1 : 2, half = count / 2;
        std::nth_element(id.begin() + first, id.begin() + first + half, id.begin() + first + count, [&](int a, int b) {
            const Triangle &x = tris[a], &y = tris[b];
            return x.a[axis] * 3 + x.e1[axis] + x.e2[axis] < y.a[axis] * 3 + y.e1[axis] + y.e2[axis];
        });
        build(id, first, half, out); // left child is always me + 1
        int right = build(id, first + half, count - half, out);
        nodes[me].left = right;
        return me;
    }
    void finish() {
        // A shadow query may stop at any blocker only if no hit could be a light.
        const auto emits = [&](const auto& surface) { return mats[surface.mat].kind == LIGHT; };
        opaqueShadows = std::none_of(spheres.begin(), spheres.end(), emits) &&
                        std::none_of(tris.begin(), tris.end(), emits);
        onlyMesh = spheres.empty() && !tris.empty();
        if (tris.empty()) return;
        std::vector<int> id(tris.size());
        std::iota(id.begin(), id.end(), 0);
        std::vector<Triangle> sorted;
        sorted.reserve(tris.size());
        build(id, 0, int(tris.size()), sorted);
        tris.swap(sorted);
    }

    bool intersect(const Ray& r, Hit& h, bool any = false) const {
        bool found = false;
        const lsr::Ray ray{{r.o.x,r.o.y,r.o.z},{r.d.x,r.d.y,r.d.z}};
        const double a=lsr::dot(ray.direction,ray.direction);
        for (const Sphere& s : spheres) {
            const lsr::Sphere sphere{{s.c.x,s.c.y,s.c.z},s.r,{}};
            // Widen before subtracting. Reject only well-separated misses.
            const auto oc=ray.origin-sphere.center;
            const double d2=lsr::dot(oc,oc), b=lsr::dot(oc,ray.direction);
            const double rr=double(s.r)*s.r;
            const double margin=64*std::numeric_limits<double>::epsilon()*(d2+rr);
            if (d2-rr > margin && (b>=0 && b*b>a*margin)) continue;
            if (b*b < a*((d2-rr)-margin)) continue;
            lsr::Hit hit{};
            if (!lsr::intersect(ray,sphere,1e-3f,h.t,hit)) continue;
            const float t = static_cast<float>(hit.t);
            if (t > 1e-3f && t < h.t) {
                if (any) return true;
                h.t=t;
                h.n={float(hit.normal.x),float(hit.normal.y),float(hit.normal.z)};
                h.mat=s.mat;
                found=true;
            }
        }
        if (r.d.y < -1e-6f) { // checker floor
            float t = (floorY - r.o.y) / r.d.y;
            if (t > 1e-3f && t < h.t) {
                if (any) return true;
                V3 p = r.o + r.d * t;
                h.t = t; h.n = {0, 1, 0};
                // Keep checker phase anchored even when the camera crosses a cell.
                const auto parity=[](double x){
                    if (std::abs(x)<2147483648.) return int(std::floor(x)) & 1;
                    return std::isfinite(x) ? int(std::fmod(std::floor(x),2.0)) & 1 : 0;
                };
                if (phaseX==0 && phaseZ==0 && std::abs(p.x)<2147483648.f && std::abs(p.z)<2147483648.f)
                    h.mat=(int(std::floor(p.x)) ^ int(std::floor(p.z))) & 1;
                else h.mat=parity(p.x+phaseX) ^ parity(p.z+phaseZ);
                found = true;
            }
        }
        if (nodes.empty()) return found;
        V3 inv{1 / r.d.x, 1 / r.d.y, 1 / r.d.z};
        int stack[64], sp = 0;
        stack[sp++] = 0;
        while (sp) {
            const int i = stack[--sp];
            const Node& n = nodes[i];
            float tx1 = (n.lo.x - r.o.x) * inv.x, tx2 = (n.hi.x - r.o.x) * inv.x;
            float ty1 = (n.lo.y - r.o.y) * inv.y, ty2 = (n.hi.y - r.o.y) * inv.y;
            float tz1 = (n.lo.z - r.o.z) * inv.z, tz2 = (n.hi.z - r.o.z) * inv.z;
            float tmin = std::max({std::min(tx1, tx2), std::min(ty1, ty2), std::min(tz1, tz2)});
            float tmax = std::min({std::max(tx1, tx2), std::max(ty1, ty2), std::max(tz1, tz2)});
            if (tmax < std::max(tmin, 0.f) || tmin > h.t) continue;
            if (!n.count) { stack[sp++] = n.left; stack[sp++] = i + 1; continue; }
            for (int k = n.first; k < n.first + n.count; ++k) { // Moller-Trumbore
                const Triangle& t = tris[k];
                V3 p = cross(r.d, t.e2);
                float det = dot(t.e1, p);
                if (std::fabs(det) < 1e-12f) continue;
                float id = 1 / det;
                V3 s = r.o - t.a;
                float u = dot(s, p) * id;
                if (u < 0 || u > 1) continue;
                V3 q = cross(s, t.e1);
                float v = dot(r.d, q) * id;
                if (v < 0 || u + v > 1) continue;
                float d = dot(t.e2, q) * id;
                if (d > 1e-3f && d < h.t) { if (any) return true; h.t = d; h.n = normalize(cross(t.e1, t.e2)); h.mat = t.mat; found = true; }
            }
        }
        return found;
    }
};

struct Rng {
    uint64_t s;
    float next() { // PCG32
        uint64_t old = s;
        s = old * 6364136223846793005ULL + 1442695040888963407ULL;
        uint32_t x = uint32_t(((old >> 18) ^ old) >> 27), rot = uint32_t(old >> 59);
        uint32_t r = (x >> rot) | (x << ((32 - rot) & 31));
        return float(r >> 8) * (1.0f / 16777216.0f);
    }
};

const V3 SUN_DIR = normalize({0.5f, 0.8f, 0.35f});
const V3 SUN{2.8f, 2.6f, 2.3f};
V3 sky(V3 d) {
    float t = std::clamp(0.5f * (d.y + 1), 0.f, 1.f);
    return V3{0.8f, 0.82f, 0.85f} * (1 - t) + V3{0.25f, 0.45f, 0.85f} * t;
}
V3 reflect(V3 d, V3 n) { return d - n * (2 * dot(d, n)); }
void basis(V3 n, V3& t, V3& b) {
    t = normalize(cross(std::fabs(n.x) > 0.9f ? V3{0, 1, 0} : V3{1, 0, 0}, n));
    b = cross(n, t);
}
V3 fresnel(float cosT, V3 f0) { // Schlick
    float k = std::pow(std::clamp(1 - cosT, 0.f, 1.f), 5.f);
    return f0 + (V3{1, 1, 1} - f0) * k;
}
float smithG1(float nx, float a2) { return 2 * nx / (nx + std::sqrt(a2 + (1 - a2) * nx * nx)); }

bool visible(const Scene& s, V3 p) {
    // The sun is above the plane. A ray already outside the root box
    // and moving away cannot reach any mesh blocker. Never skip spheres.
    if (s.onlyMesh && SUN_DIR.y>0) {
        const auto& box=s.nodes.front();
        if ((SUN_DIR.x>=0 && p.x>box.hi.x) || p.y>box.hi.y ||
            (SUN_DIR.z>=0 && p.z>box.hi.z)) return true;
    }
    Hit h;
    if (s.opaqueShadows) return !s.intersect({p, SUN_DIR}, h, true);
    return !s.intersect({p, SUN_DIR}, h) || s.mats[h.mat].kind == LIGHT;
}

// Refraction/reflection for glass. u selects the branch by Fresnel weight.
Ray glass(const Ray& r, V3 p, V3 n, float ior, float u) {
    bool entering = dot(r.d, n) < 0;
    V3 nn = entering ? n : n * -1.f;
    float eta = entering ? 1 / ior : ior, c = -dot(r.d, nn), k = 1 - eta * eta * (1 - c * c);
    float r0 = (1 - ior) / (1 + ior); r0 *= r0;
    float fr = k < 0 ? 1 : r0 + (1 - r0) * std::pow(1 - (entering ? c : std::sqrt(k)), 5.f);
    if (u < fr) return {p + nn * 2e-3f, reflect(r.d, nn)};
    return {p - nn * 2e-3f, normalize(r.d * eta + nn * (eta * c - std::sqrt(k)))};
}

#ifdef MTB_HM23_OFFLINE
// Only for widened FP32 colour samples, in blocks of at most 32.
// Each accepted term is a multiple of 2^-41. The absolute sum is at
// most 32*32, so every partial sum needs at most 52 significant bits.
double colour_sum(const double (&samples)[32], std::size_t count) noexcept {
    double sum = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const double x = samples[i];
        if (!(x == 0 || (x >= 0x1p-18 && x <= 32)))
            return mtb::ai::creative::h30::sum(samples, count);
        sum += x;
    }
    return sum;
}
#endif
struct Sample { V3 colour, albedo, normal; };

Sample trace(const Scene& s, Ray r, const RenderOptions& o, Rng& rng) {
    Sample out;
    V3 through{1, 1, 1}, L;
    bool first = true;
    for (int bounce = 0; bounce < o.bounces; ++bounce) {
        Hit h;
        if (!s.intersect(r, h)) {
            L = L + through * sky(r.d);
            if (first) out.albedo = {1, 1, 1};
            break;
        }
        const Mat& m = s.mats[h.mat];
        V3 p = r.o + r.d * h.t;
        V3 n = dot(h.n, r.d) < 0 ? h.n : h.n * -1.f;
        if (first && m.kind != GLASS) { out.albedo = m.colour; out.normal = n; first = false; }
        if (m.kind == LIGHT) { L = L + through * m.colour; break; }
        if (m.kind == GLASS) { through = through * m.colour; r = glass(r, p, h.n, m.ior, rng.next()); continue; }
        V3 above = p + n * 1e-3f, view = r.d * -1.f;
        float nv = std::max(1e-4f, dot(n, view)), nl = dot(n, SUN_DIR);
        if (!o.path) { // Whitted: direct light and shadows; mirrors recurse
            if (m.kind == METAL) { through = through * fresnel(nv, m.colour); r = {above, reflect(r.d, n)}; continue; }
            V3 light = sky(n) * 0.35f;
            if (nl > 0 && visible(s, above)) light = light + SUN * (nl / PI);
            L = L + through * m.colour * light;
            break;
        }
        if (m.kind == DIFFUSE) {
            if (nl > 0 && visible(s, above)) L = L + through * m.colour * SUN * (nl / PI);
            float u1 = rng.next(), u2 = rng.next(), rad = std::sqrt(u1), a = 2 * PI * u2;
            V3 t, b; basis(n, t, b);
            r = {above, normalize(t * (rad * std::cos(a)) + b * (rad * std::sin(a)) + n * std::sqrt(1 - u1))};
            through = through * m.colour; // cosine-weighted Lambert
        } else { // GGX microfacet metal
            float alpha = std::max(0.02f, m.rough * m.rough), a2 = alpha * alpha;
            if (nl > 0 && visible(s, above)) {
                V3 hv = normalize(view + SUN_DIR);
                float nh = std::max(0.f, dot(n, hv)), den = nh * nh * (a2 - 1) + 1;
                float D = a2 / (PI * den * den), G = smithG1(nv, a2) * smithG1(nl, a2);
                L = L + through * fresnel(std::max(0.f, dot(view, hv)), m.colour) * SUN * (D * G / (4 * nv));
            }
            float u1 = rng.next(), u2 = rng.next();
            float ct = std::sqrt((1 - u1) / (1 + (a2 - 1) * u1)), st = std::sqrt(std::max(0.f, 1 - ct * ct)), ph = 2 * PI * u2;
            V3 t, b; basis(n, t, b);
            V3 hv = normalize(t * (st * std::cos(ph)) + b * (st * std::sin(ph)) + n * ct);
            V3 d = reflect(r.d, hv);
            float dl = dot(n, d), vh = std::max(1e-4f, dot(view, hv)), nh = std::max(1e-4f, dot(n, hv));
            if (dl <= 0) break;
            through = through * fresnel(vh, m.colour) * (smithG1(nv, a2) * smithG1(dl, a2) * vh / (nv * nh));
            r = {above, d};
        }
        if (bounce >= 3) { // Russian roulette
            float q = std::clamp(std::max({through.x, through.y, through.z}), 0.05f, 0.95f);
            if (rng.next() > q) break;
            through = through * (1 / q);
        }
    }
    out.colour = {std::min(L.x, 20.f), std::min(L.y, 20.f), std::min(L.z, 20.f)};
    return out;
}

// Edge-avoiding a-trous wavelet filter on lighting with the surface colour divided out.
void denoise(std::vector<V3>& c, const std::vector<V3>& alb, const std::vector<V3>& nrm, int w, int h) {
    auto& a = c; // Input is consumed before the first filter pass.
    std::vector<V3> b(c.size());
    for (size_t i = 0; i < c.size(); ++i)
        a[i] = {c[i].x / (alb[i].x + 0.02f), c[i].y / (alb[i].y + 0.02f), c[i].z / (alb[i].z + 0.02f)};
    const float k[3] = {0.375f, 0.25f, 0.0625f};
    for (int it = 0, step = 1; it < 4; ++it, step *= 2) {
        float sigma = 0.8f / float(1 << it);
        // Opposite taps have identical squared distances. Visit pairs once
        // within each band, accumulating in the original dy,dx order.
        // Stride phases never interact. Recompute only cross-band taps.
        const int bands = std::max(1, std::min((h + 31) / 32, (threadCount()+step-1)/step));
        parallelFor(step*bands, [&](int start, int end) {
            struct Acc { V3 rgb; float weight = 0; };
            std::vector<Acc> ring(size_t(3)*w);
            for (int job=start; job<end; ++job) {
                const int phase=job%step, band=job/step;
                const int rows=(h+step-1-phase)/step;
                const int first=phase+step*(rows*band/bands);
                const int last=phase+step*(rows*(band+1)/bands);
                // Seed the first rows from preceding bands before local pairs.
                for (int y=std::max(phase,first-2*step); y<last; y+=step) {
                    Acc* row=ring.data()+size_t((y/step)%3)*w;
                    for (int x=0; x<w; ++x) {
                        const size_t i=size_t(y)*w+x;
                        Acc sum=row[x];
                        for (int dy=0;dy<=2;dy++) {
                            int qy=y+dy*step;
                            if (qy<first || qy>=h) continue;
                            Acc* next=ring.data()+size_t((qy/step)%3)*w;
                            for (int dx=dy ? -2 : 0; dx<=2; dx++) {
                                int qx=x+dx*step;
                                if(qx<0 || qx>=w) continue;
                                size_t j=size_t(qy)*w+qx;
                                V3 dc=a[i]-a[j], dn=nrm[i]-nrm[j], da=alb[i]-alb[j];
                                float wt=k[std::abs(dx)]*k[dy]*
                                    std::exp(-dot(dc,dc)/(sigma*sigma)-dot(dn,dn)*16-dot(da,da)*64);
                                if(y>=first) {
                                    sum.rgb=sum.rgb+a[j]*wt;
                                    sum.weight+=wt;
                                }
                                if(j!=i && qy<last) {
                                    auto& other=next[qx];
                                    other.rgb=other.rgb+a[i]*wt;
                                    other.weight+=wt;
                                }
                            }
                        }
                        if(y>=first) b[i]=sum.rgb*(1/sum.weight);
                        row[x]={};
                    }
                }
            }
        });
        a.swap(b);
    }
    for (size_t i = 0; i < c.size(); ++i) c[i] = a[i] * (alb[i] + V3{0.02f, 0.02f, 0.02f});
}

uint8_t tonemap(float x) { // ACES fit (Narkowicz) then sRGB
    // For x >= 8 the fitted numerator exceeds the denominator.
    // Saturate before a finite bright input can overflow both products.
    if (x >= 8.f) return 255;
    x = std::max(0.f, x);
    x = std::clamp((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f), 0.f, 1.f);
    float s = x <= 0.0031308f ? x * 12.92f : 1.055f * std::pow(x, 1 / 2.4f) - 0.055f;
    return uint8_t(s * 255 + 0.5f);
}
} // namespace

Image render(const Mesh* obj, const RenderOptions& o) {
    if (o.width < 8 || o.height < 8 || o.width > 16384 || o.height > 16384 || o.spp < 1) fail("bad render settings");
    Scene s;
    s.mats = {{DIFFUSE, {0.72f, 0.72f, 0.72f}}, {DIFFUSE, {0.25f, 0.27f, 0.3f}},
              {DIFFUSE, {0.75f, 0.18f, 0.12f}}, {METAL, {0.95f, 0.72f, 0.35f}, 0.25f},
              {GLASS, {0.97f, 0.99f, 0.98f}}, {METAL, {0.9f, 0.9f, 0.92f}, 0.05f}, {LIGHT, {6, 5, 4}}};
    V3 eye{0, 2.2f, 6.2f}, look{0, 0.8f, 0};
    float radius = 2.6f;
    if (o.view) {
        if (!obj || obj->v.empty()) fail("world view requires a mesh");
        const auto& view=*o.view;
        const auto camera=view.frame.current();
        const auto shift=view.frame.local(view.anchor);
        eye={};
        look=relativePosition(view.target,camera);
        if (!(length(cross(look,{0,1,0}))>0) || !std::isfinite(length(look))) fail("bad world view direction");
        s.floorY=world::narrow(shift.y);
        s.phaseX=std::fmod(-shift.x,2.0);
        s.phaseZ=std::fmod(-shift.z,2.0);
        s.add(*obj,[shift](V3 v){
            return V3{world::narrow(v.x+shift.x),world::narrow(v.y+shift.y),world::narrow(v.z+shift.z)};
        },3);
    } else if (obj) { // scale the model to a 2-unit radius and stand it on the floor
        if (obj->v.empty()) fail("empty mesh");
        V3 lo=obj->v.front(), hi=lo;
        for (V3 v : obj->v) {
            if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) fail("invalid mesh position");
            lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
            hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
        }
        // Subtract before scaling. A large scaled vertex plus a nearly
        // opposite translation loses detail, even with a finite result.
        const double cx = (double(lo.x)+hi.x)*0.5, cz = (double(lo.z)+hi.z)*0.5;
        const double diagonal = std::hypot(double(hi.x)-lo.x, double(hi.y)-lo.y, double(hi.z)-lo.z);
        const double scale = 4.0 / std::max(1e-6, diagonal);
        s.add(*obj, [=](V3 v) {
            return V3{float((v.x-cx)*scale), float((double(v.y)-lo.y)*scale), float((v.z-cz)*scale)};
        }, 3);
    } else {
        s.spheres = {{{-2.1f, 0.9f, 0}, 0.9f, 2}, {{2.1f, 0.9f, -0.3f}, 0.9f, 5},
                     {{0.7f, 0.55f, 1.7f}, 0.55f, 4}, {{-0.9f, 0.25f, 1.9f}, 0.25f, 6}};
        s.add(makeShape("torus", 96, 1), [](V3 v){ return v + V3{0, 0.45f, 0}; }, 3);
        eye = {0, 2.6f, 6.4f}; radius = 3;
    }
    (void)radius;
    s.finish();
    V3 fwd = normalize(look - eye), right = normalize(cross(fwd, {0, 1, 0})), up = cross(right, fwd);
    float tanHalf = std::tan(20.f * PI / 180), aspect = float(o.width) / o.height;
    int spp = o.path ? o.spp : std::min(o.spp, 4);
    size_t n = size_t(o.width) * o.height;
    const bool guides = o.path && o.denoise;
    std::vector<V3> colour(n), albedo(guides ? n : 0), normal(guides ? n : 0);
    parallelFor(o.height, [&](int b, int e) {
#ifdef MTB_HM23_OFFLINE
        namespace hm=mtb::ai::creative::h30;
        hm::Counters stats;
        hm::Scope offline(stats);
        double rgb[3][32];
#endif
        for (int y = b; y < e; ++y)
            for (int x = 0; x < o.width; ++x) {
                size_t i = size_t(y) * o.width + x;
                Rng rng{(uint64_t(o.seed) << 40) ^ (uint64_t(i) * 0x9E3779B97F4A7C15ULL)};
                rng.next();
                lsr::Vec3 c{};
                V3 a, nn;
#ifdef MTB_CAPTURE
                std::ostringstream samples;
                samples << std::setprecision(17);
#endif
                for (int k = 0; k < spp; ++k) {
                    float jx = o.path ? rng.next() : (k % 2 + 0.5f) / 2, jy = o.path ? rng.next() : (k / 2 + 0.5f) / 2;
                    float u = (2 * (x + jx) / o.width - 1) * tanHalf * aspect;
                    float v = (1 - 2 * (y + jy) / o.height) * tanHalf;
                    Sample sm = trace(s, {eye, normalize(fwd + right * u + up * v)}, o, rng);
#ifdef MTB_HM23_OFFLINE
                    // Fixed workspace per worker. No allocation per ray.
                    const int j=k%32;
                    rgb[0][j]=sm.colour.x; rgb[1][j]=sm.colour.y; rgb[2][j]=sm.colour.z;
                    if(j==31 || k==spp-1){
                        const auto count=static_cast<std::size_t>(j+1);
                        c=c+lsr::Vec3{colour_sum(rgb[0],count),colour_sum(rgb[1],count),colour_sum(rgb[2],count)};
                    }
#else
                    c = c + lsr::Vec3{sm.colour.x,sm.colour.y,sm.colour.z};
#endif
#ifdef MTB_CAPTURE
                    samples << ' ' << sm.colour.x << ' ' << sm.colour.y << ' ' << sm.colour.z;
#endif
                    if (guides) { a = a + sm.albedo; nn = nn + sm.normal; }
                }
                const auto mean = c / double(spp);
#ifdef MTB_CAPTURE
                std::osyncstream(std::cout) << std::setprecision(17) << spp << ' ' << mean.x << ' ' << mean.y << ' ' << mean.z << samples.str() << '\n';
#endif
                colour[i] = {float(mean.x),float(mean.y),float(mean.z)};
                if (guides) { albedo[i] = a * (1.f / spp); normal[i] = nn * (1.f / spp); }
            }
#ifdef MTB_HM23_OFFLINE
        if(stats.rejected) fail("HM rejected offline render input");
#endif
    });
    if (o.path && o.denoise) denoise(colour, albedo, normal, o.width, o.height);
    Image im(o.width, o.height);
    parallelFor(o.height, [&](int begin, int end) {
    for (size_t i = size_t(begin)*o.width; i < size_t(end)*o.width; ++i) {
        im.px[i * 3] = tonemap(colour[i].x);
        im.px[i * 3 + 1] = tonemap(colour[i].y);
        im.px[i * 3 + 2] = tonemap(colour[i].z);
    }
    });
    return im;
}
} // namespace mtb
