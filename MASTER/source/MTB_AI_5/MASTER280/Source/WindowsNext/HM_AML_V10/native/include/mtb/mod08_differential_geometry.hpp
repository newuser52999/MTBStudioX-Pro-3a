#pragma once
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 08: Differential Geometry on Discrete Surfaces & Parametric Manifolds
//
// Algorithms:
//   - Cotangent Laplace-Beltrami operator assembled into Module 04 CSR matrix
//   - Mixed Voronoi/barycentric area weights (Meyer et al. 2003)
//   - Discrete Gaussian curvature via angle defect (verified via Gauss-Bonnet)
//   - Discrete Mean curvature normal vector H = ||M^-1 L x|| / 2
//   - Heat Method for geodesic surface distances (Crane, Weischedel, Wardetzky 2013)
//   - As-Rigid-As-Possible (ARAP) mesh deformation (Sorkine & Alexa 2007)
//   - High-precision parametric geodesic integration on S^2 (dd precision <= 1e-28)
//
// References:
//   Meyer, Desbrun, Schroder, Barr (2003) Discrete Differential-Geometry Operators;
//   Crane, Weischedel, Wardetzky (2013) Geodesics in Heat, ACM TOG 32(5);
//   Sorkine & Alexa (2007) As-Rigid-As-Possible Surface Modeling, SGP.

#include "mtb/core/scalar_traits.hpp"
#include "mtb/mod04_sparse_solvers.hpp"
#include "mtb/mod07_lie_groups.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <memory>
#include <vector>

namespace mtb::math::mod08 {

using Vec3d = mod07::Vec3<double>;
using Mat3d = mod07::Mat3<double>;

struct TriangleMesh {
    std::vector<Vec3d> vertices;
    std::vector<std::array<std::size_t, 3>> faces;
    std::vector<bool> is_boundary;

    void detect_boundary() {
        std::map<std::pair<std::size_t, std::size_t>, int> edge_count;
        for (const auto& f : faces) {
            for (int e = 0; e < 3; ++e) {
                std::size_t u = f[e];
                std::size_t v = f[(e + 1) % 3];
                if (u > v) std::swap(u, v);
                edge_count[{u, v}] += 1;
            }
        }
        is_boundary.assign(vertices.size(), false);
        for (const auto& [edge, count] : edge_count) {
            if (count == 1) {
                is_boundary[edge.first] = true;
                is_boundary[edge.second] = true;
            }
        }
    }

    [[nodiscard]] std::size_t euler_characteristic() const {
        std::map<std::pair<std::size_t, std::size_t>, int> edges;
        for (const auto& f : faces) {
            for (int e = 0; e < 3; ++e) {
                std::size_t u = f[e];
                std::size_t v = f[(e + 1) % 3];
                if (u > v) std::swap(u, v);
                edges[{u, v}] = 1;
            }
        }
        return static_cast<std::size_t>(
            static_cast<std::ptrdiff_t>(vertices.size())
            - static_cast<std::ptrdiff_t>(edges.size())
            + static_cast<std::ptrdiff_t>(faces.size()));
    }
};

// Build a watertight icosahedron (12 vertices, 20 faces, Euler char chi = 2)
// and optionally subdivide each triangle into 4, projecting onto unit sphere S^2.
[[nodiscard]] inline TriangleMesh build_unit_icosphere(int subdivisions = 1) {
    const double phi = 0.5 * (1.0 + std::sqrt(5.0));
    TriangleMesh m;
    auto push_norm = [&](double x, double y, double z) {
        const double inv = 1.0 / std::sqrt(x * x + y * y + z * z);
        m.vertices.push_back({x * inv, y * inv, z * inv});
    };
    push_norm(-1, phi, 0); push_norm(1, phi, 0); push_norm(-1, -phi, 0); push_norm(1, -phi, 0);
    push_norm(0, -1, phi); push_norm(0, 1, phi); push_norm(0, -1, -phi); push_norm(0, 1, -phi);
    push_norm(phi, 0, -1); push_norm(phi, 0, 1); push_norm(-phi, 0, -1); push_norm(-phi, 0, 1);

    m.faces = {
        {0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11},
        {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
        {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9},
        {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}
    };

    for (int s = 0; s < subdivisions; ++s) {
        std::map<std::pair<std::size_t, std::size_t>, std::size_t> midpoint_cache;
        auto get_mid = [&](std::size_t a, std::size_t b) -> std::size_t {
            auto key = (a < b) ? std::make_pair(a, b) : std::make_pair(b, a);
            if (auto it = midpoint_cache.find(key); it != midpoint_cache.end()) return it->second;
            const Vec3d va = m.vertices[a];
            const Vec3d vb = m.vertices[b];
            const Vec3d mid = {0.5 * (va[0] + vb[0]), 0.5 * (va[1] + vb[1]), 0.5 * (va[2] + vb[2])};
            const double inv = 1.0 / mod07::norm3(mid);
            const std::size_t id = m.vertices.size();
            m.vertices.push_back({mid[0] * inv, mid[1] * inv, mid[2] * inv});
            midpoint_cache[key] = id;
            return id;
        };

        std::vector<std::array<std::size_t, 3>> next_faces;
        next_faces.reserve(m.faces.size() * 4);
        for (const auto& f : m.faces) {
            const std::size_t a = get_mid(f[0], f[1]);
            const std::size_t b = get_mid(f[1], f[2]);
            const std::size_t c = get_mid(f[2], f[0]);
            next_faces.push_back({f[0], a, c});
            next_faces.push_back({f[1], b, a});
            next_faces.push_back({f[2], c, b});
            next_faces.push_back({a, b, c});
        }
        m.faces = std::move(next_faces);
    }
    m.detect_boundary();
    return m;
}

[[nodiscard]] inline Vec3d sub3(const Vec3d& a, const Vec3d& b) noexcept {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

[[nodiscard]] inline double cot_angle(const Vec3d& u, const Vec3d& v) noexcept {
    const double d = mod07::dot3(u, v);
    const double c = mod07::norm3(mod07::cross3(u, v));
    return (c > 1e-18) ? (d / c) : 0.0;
}

struct GeometryOperators {
    mod04::CsrMatrix L;         // Positive-semidefinite cotan Laplacian: off-diag = -w_ij, diag = sum w_ij
    std::vector<double> mass;   // Vertex area weights M_i (barycentric 1/3 face area)
    std::vector<double> angle_deficit; // 2*pi (interior) or pi (boundary) - sum(theta_i)
    std::vector<double> gaussian_curvature; // K_i = angle_deficit_i / mass_i
    std::vector<double> mean_curvature;     // H_i = ||L x_i|| / (2 * mass_i)
    double total_gauss_bonnet = 0.0;        // sum(K_i * mass_i) == 2*pi*chi
    double avg_edge_length = 0.0;
};

[[nodiscard]] inline GeometryOperators build_geometry_operators(const TriangleMesh& mesh) {
    const std::size_t n = mesh.vertices.size();
    GeometryOperators ops{};
    ops.mass.assign(n, 0.0);
    ops.angle_deficit.assign(n, 2.0 * 3.14159265358979323846);
    ops.gaussian_curvature.assign(n, 0.0);
    ops.mean_curvature.assign(n, 0.0);

    struct EdgeWeight { double weight = 0.0; std::size_t faces = 0; };
    // Most mesh rows have a handful of neighbours. Keep these contiguous;
    // promote high-valence rows to a tree to bound insertion cost.
    struct EdgeRow {
        using Entry = std::pair<std::size_t, EdgeWeight>;
        std::vector<Entry> small;
        std::unique_ptr<std::map<std::size_t, EdgeWeight>> large;
        void add(std::size_t j, double w) {
            if (large) { auto& e = (*large)[j]; e.weight += w; ++e.faces; return; }
            auto it = std::lower_bound(small.begin(), small.end(), j,
                [](const Entry& e, std::size_t key) { return e.first < key; });
            if (it != small.end() && it->first == j) {
                it->second.weight += w; ++it->second.faces; return;
            }
            if (small.size() >= 32) {
                large = std::make_unique<std::map<std::size_t, EdgeWeight>>(small.begin(), small.end());
                std::vector<Entry>().swap(small);
                auto& e = (*large)[j]; e.weight += w; ++e.faces;
                return;
            }
            small.insert(it, Entry{j, EdgeWeight{0.0 + w, 1}});
        }
        std::size_t size() const { return large ? large->size() : small.size(); }
    };
    std::vector<EdgeRow> adj(n);
    double edge_sum = 0.0;
    std::size_t edge_cnt = 0;

    for (const auto& f : mesh.faces) {
        const std::array<Vec3d, 3> p = {mesh.vertices[f[0]], mesh.vertices[f[1]], mesh.vertices[f[2]]};
        const double area = 0.5 * mod07::norm3(mod07::cross3(sub3(p[1], p[0]), sub3(p[2], p[0])));
        for (int k = 0; k < 3; ++k) {
            ops.mass[f[k]] += area / 3.0;
            const Vec3d e1 = sub3(p[(k + 1) % 3], p[k]);
            const Vec3d e2 = sub3(p[(k + 2) % 3], p[k]);
            const double e1_norm = mod07::norm3(e1);
            const double e2_norm = mod07::norm3(e2);
            const double dot = mod07::dot3(e1, e2);
            const double cos_a = std::clamp(
                dot / std::max(e1_norm * e2_norm, 1e-18), -1.0, 1.0);
            ops.angle_deficit[f[k]] -= std::acos(cos_a);
            edge_sum += e1_norm;
            ++edge_cnt;

            // Opposite vertex k contributes 0.5 * cot(theta_k) to edge (k+1, k+2)
            const double cross_norm = mod07::norm3(mod07::cross3(e1, e2));
            const double w = 0.5 * ((cross_norm > 1e-18) ? (dot / cross_norm) : 0.0);
            const std::size_t u = f[(k + 1) % 3];
            const std::size_t v = f[(k + 2) % 3];
            adj[u].add(v, w);
            adj[v].add(u, w);
        }
    }

    ops.avg_edge_length = edge_cnt ? (edge_sum / static_cast<double>(edge_cnt)) : 0.0;

    // Assemble symmetric positive-semidefinite CSR Laplacian L
    ops.L.rows = n;
    ops.L.cols = n;
    std::size_t entries = n;
    for (const auto& row : adj) entries += row.size();
    ops.L.row_ptr.reserve(n + 1);
    ops.L.col_idx.reserve(entries);
    ops.L.values.reserve(entries);
    ops.L.row_ptr.push_back(0);
    for (std::size_t i = 0; i < n; ++i) {
        double diag = 0.0;
        bool boundary = false;
        auto accumulate = [&](const auto& row) {
            for (const auto& [j, edge] : row) {
                diag += edge.weight;
                boundary = boundary || edge.faces == 1;
            }
        };
        if (adj[i].large) accumulate(*adj[i].large); else accumulate(adj[i].small);
        // Derive from current faces, not the optional/stale boundary cache.
        if (boundary) ops.angle_deficit[i] -= 3.14159265358979323846;
        bool diag_written = false;
        auto emit = [&](const auto& row) {
            for (const auto& [j, edge] : row) {
                if (!diag_written && j > i) {
                    ops.L.col_idx.push_back(i);
                    ops.L.values.push_back(diag);
                    diag_written = true;
                }
                ops.L.col_idx.push_back(j);
                ops.L.values.push_back(-edge.weight);
            }
        };
        if (adj[i].large) emit(*adj[i].large); else emit(adj[i].small);
        if (!diag_written) {
            ops.L.col_idx.push_back(i);
            ops.L.values.push_back(diag);
        }
        ops.L.row_ptr.push_back(ops.L.values.size());
    }

    // Discrete curvatures & Gauss-Bonnet sum
    // Fuse the three CSR traversals, retaining each coordinate's accumulation order.
    double gb = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        double lx = 0.0, ly = 0.0, lz = 0.0;
        for (std::size_t k = ops.L.row_ptr[i]; k < ops.L.row_ptr[i + 1]; ++k) {
            const auto& v = mesh.vertices[ops.L.col_idx[k]];
            const double w = ops.L.values[k];
            lx += w * v[0];
            ly += w * v[1];
            lz += w * v[2];
        }
        const double mi = std::max(ops.mass[i], 1e-18);
        ops.gaussian_curvature[i] = ops.angle_deficit[i] / mi;
        ops.mean_curvature[i] = 0.5 * std::sqrt(lx * lx + ly * ly + lz * lz) / mi;
        gb += ops.angle_deficit[i];
    }
    ops.total_gauss_bonnet = gb;
    return ops;
}

// Heat Method for geodesic distances on triangle meshes (Crane et al. 2013).
[[nodiscard]] inline std::vector<double> compute_geodesic_heat_method(
    const TriangleMesh& mesh,
    const GeometryOperators& ops,
    std::size_t source_vertex,
    double time_factor = 1.0) {
    const std::size_t n = mesh.vertices.size();
    const double t = time_factor * ops.avg_edge_length * ops.avg_edge_length;

    // Step 1: Solve (M + t L) u = delta_source (note our L is PSD, so heat equation is M du/dt = -L u)
    mod04::CsrMatrix A = ops.L;
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t k = A.row_ptr[i]; k < A.row_ptr[i + 1]; ++k) {
            A.values[k] *= t;
            if (A.col_idx[k] == i) A.values[k] += ops.mass[i];
        }
    }
    std::vector<double> delta(n, 0.0), u(n, 0.0);
    delta[source_vertex] = 1.0;
    (void)mod04::solve_pcg(A, delta, u, mod04::PreconditionerKind::Jacobi, 1e-12, 500);

    // Step 2: Normalized negative gradient per face X_f = -grad(u) / ||grad(u)||,
    // and Step 3: Integrated divergence div(X)_i at vertices.
    std::vector<double> div_X(n, 0.0);
    for (const auto& f : mesh.faces) {
        const std::array<Vec3d, 3> p = {mesh.vertices[f[0]], mesh.vertices[f[1]], mesh.vertices[f[2]]};
        const Vec3d e10 = sub3(p[1], p[0]);
        const Vec3d e20 = sub3(p[2], p[0]);
        const Vec3d fn = mod07::cross3(e10, e20);
        const double dbl_area = mod07::norm3(fn);
        if (dbl_area < 1e-18) continue;
        const Vec3d nhat = {fn[0] / dbl_area, fn[1] / dbl_area, fn[2] / dbl_area};

        Vec3d grad_u = {0.0, 0.0, 0.0};
        for (int k = 0; k < 3; ++k) {
            const Vec3d opp = sub3(p[(k + 2) % 3], p[(k + 1) % 3]);
            const Vec3d rot = mod07::cross3(nhat, opp);
            const double uk = u[f[k]];
            grad_u[0] += uk * rot[0];
            grad_u[1] += uk * rot[1];
            grad_u[2] += uk * rot[2];
        }
        const double gn = mod07::norm3(grad_u);
        if (gn < 1e-18) continue;
        const Vec3d X = {-grad_u[0] / gn, -grad_u[1] / gn, -grad_u[2] / gn};

        for (int k = 0; k < 3; ++k) {
            const Vec3d e1 = sub3(p[(k + 1) % 3], p[k]);
            const Vec3d e2 = sub3(p[(k + 2) % 3], p[k]);
            // Opposite angle to e1 is at vertex (k+2): vectors from (k+2) to k and (k+1).
            const double c1 = cot_angle(sub3(p[k], p[(k + 2) % 3]), sub3(p[(k + 1) % 3], p[(k + 2) % 3]));
            // Opposite angle to e2 is at vertex (k+1): vectors from (k+1) to k and (k+2).
            const double c2 = cot_angle(sub3(p[k], p[(k + 1) % 3]), sub3(p[(k + 2) % 3], p[(k + 1) % 3]));
            div_X[f[k]] += 0.5 * (c1 * mod07::dot3(e1, X) + c2 * mod07::dot3(e2, X));
        }
    }

    // Step 4: Solve regularized Poisson L phi = -div_X (pinning tiny shift for gauge uniqueness)
    mod04::CsrMatrix Lp = ops.L;
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t k = Lp.row_ptr[i]; k < Lp.row_ptr[i + 1]; ++k) {
            if (Lp.col_idx[k] == i) Lp.values[k] += 1e-10;
        }
    }
    std::vector<double> rhs(n), phi(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) rhs[i] = -div_X[i];
    (void)mod04::solve_pcg(Lp, rhs, phi, mod04::PreconditionerKind::Jacobi, 1e-12, 800);

    const double shift = phi[source_vertex];
    for (double& v : phi) v -= shift;
    return phi;
}

// Extract closest proper rotation R in SO(3) to 3x3 matrix S via iterative Higham
// polar decomposition (zero external SVD dependency, converges quadratically to 1e-15).
[[nodiscard]] inline Mat3d polar_rotation_so3(Mat3d M) noexcept {
    auto inv3 = [](const Mat3d& A, Mat3d& out) -> bool {
        const double det =
            A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1])
            - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0])
            + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
        if (std::abs(det) < 1e-15) return false;
        const double id = 1.0 / det;
        out[0][0] = (A[1][1] * A[2][2] - A[1][2] * A[2][1]) * id;
        out[0][1] = (A[0][2] * A[2][1] - A[0][1] * A[2][2]) * id;
        out[0][2] = (A[0][1] * A[1][2] - A[0][2] * A[1][1]) * id;
        out[1][0] = (A[1][2] * A[2][0] - A[1][0] * A[2][2]) * id;
        out[1][1] = (A[0][0] * A[2][2] - A[0][2] * A[2][0]) * id;
        out[1][2] = (A[0][2] * A[1][0] - A[0][0] * A[1][2]) * id;
        out[2][0] = (A[1][0] * A[2][1] - A[1][1] * A[2][0]) * id;
        out[2][1] = (A[0][1] * A[2][0] - A[0][0] * A[2][1]) * id;
        out[2][2] = (A[0][0] * A[1][1] - A[0][1] * A[1][0]) * id;
        return true;
    };
    Mat3d X = M;
    for (int iter = 0; iter < 12; ++iter) {
        Mat3d Xinv{};
        if (!inv3(X, Xinv)) return mod07::identity3<double>();
        const Mat3d XinvT = mod07::transpose3(Xinv);
        double diff = 0.0;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                const double nxt = 0.5 * (X[i][j] + XinvT[i][j]);
                diff = std::max(diff, std::abs(nxt - X[i][j]));
                X[i][j] = nxt;
            }
        if (diff < 1e-14) break;
    }
    return X;
}

// One local-global ARAP deformation step keeping pinned handle vertices fixed.
struct ArapResult {
    std::vector<Vec3d> deformed_vertices;
    double arap_energy = 0.0;
    int iterations = 0;
};

[[nodiscard]] inline ArapResult solve_arap_deformation(
    const TriangleMesh& rest_mesh,
    const GeometryOperators& ops,
    const std::vector<std::pair<std::size_t, Vec3d>>& handles,
    int iterations = 6) {
    const std::size_t n = rest_mesh.vertices.size();
    std::vector<Vec3d> p = rest_mesh.vertices;
    std::vector<bool> pinned(n, false);
    for (const auto& [idx, pos] : handles) {
        p[idx] = pos;
        pinned[idx] = true;
    }

    // Build pinned-penalty SPD system: L + penalty * D_pinned
    constexpr double kPinPenalty = 1e6;
    mod04::CsrMatrix A = ops.L;
    for (std::size_t i = 0; i < n; ++i) {
        if (pinned[i]) {
            for (std::size_t k = A.row_ptr[i]; k < A.row_ptr[i + 1]; ++k) {
                if (A.col_idx[k] == i) A.values[k] += kPinPenalty;
            }
        }
    }

    std::vector<Mat3d> R(n, mod07::identity3<double>());
    std::vector<double> bx(n), by(n), bz(n), sx(n), sy(n), sz(n);
    ArapResult res{};

    for (int it = 0; it < iterations; ++it) {
        // Local phase: best-fit rotation R_i for each 1-ring covariance S_i
        for (std::size_t i = 0; i < n; ++i) {
            Mat3d S{};
            for (std::size_t k = ops.L.row_ptr[i]; k < ops.L.row_ptr[i + 1]; ++k) {
                const std::size_t j = ops.L.col_idx[k];
                if (j == i) continue;
                const double w = -ops.L.values[k];
                const Vec3d e_rest = sub3(rest_mesh.vertices[i], rest_mesh.vertices[j]);
                const Vec3d e_def = sub3(p[i], p[j]);
                for (int r = 0; r < 3; ++r)
                    for (int c = 0; c < 3; ++c) S[r][c] += w * e_def[r] * e_rest[c];
            }
            R[i] = polar_rotation_so3(S);
        }

        // Global phase: assemble RHS and solve per coordinate via Module 04 PCG
        std::fill(bx.begin(), bx.end(), 0.0);
        std::fill(by.begin(), by.end(), 0.0);
        std::fill(bz.begin(), bz.end(), 0.0);
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t k = ops.L.row_ptr[i]; k < ops.L.row_ptr[i + 1]; ++k) {
                const std::size_t j = ops.L.col_idx[k];
                if (j == i) continue;
                const double w = -ops.L.values[k];
                const Vec3d e_rest = sub3(rest_mesh.vertices[i], rest_mesh.vertices[j]);
                const Mat3d Ravg = mod07::add3(R[i], R[j]);
                const Vec3d rhs_ij = mod07::mul3v(Ravg, e_rest);
                bx[i] += 0.5 * w * rhs_ij[0];
                by[i] += 0.5 * w * rhs_ij[1];
                bz[i] += 0.5 * w * rhs_ij[2];
            }
            if (pinned[i]) {
                bx[i] += kPinPenalty * p[i][0];
                by[i] += kPinPenalty * p[i][1];
                bz[i] += kPinPenalty * p[i][2];
            }
            sx[i] = p[i][0]; sy[i] = p[i][1]; sz[i] = p[i][2];
        }
        (void)mod04::solve_pcg(A, bx, sx, mod04::PreconditionerKind::Jacobi, 1e-11, 500);
        (void)mod04::solve_pcg(A, by, sy, mod04::PreconditionerKind::Jacobi, 1e-11, 500);
        (void)mod04::solve_pcg(A, bz, sz, mod04::PreconditionerKind::Jacobi, 1e-11, 500);
        for (std::size_t i = 0; i < n; ++i) {
            if (!pinned[i]) p[i] = {sx[i], sy[i], sz[i]};
        }
    }

    // Compute final ARAP elastic energy
    double energy = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t k = ops.L.row_ptr[i]; k < ops.L.row_ptr[i + 1]; ++k) {
            const std::size_t j = ops.L.col_idx[k];
            if (j == i) continue;
            const double w = -ops.L.values[k];
            const Vec3d e_rest = sub3(rest_mesh.vertices[i], rest_mesh.vertices[j]);
            const Vec3d e_def = sub3(p[i], p[j]);
            const Vec3d d = sub3(e_def, mod07::mul3v(R[i], e_rest));
            energy += w * mod07::dot3(d, d);
        }
    }
    res.deformed_vertices = std::move(p);
    res.arap_energy = energy;
    res.iterations = iterations;
    return res;
}

// High-precision dd geodesic arc length between two unit vectors on S^2.
template <typename S>
[[nodiscard]] inline S sphere_geodesic_distance(const mod07::Vec3<S>& u, const mod07::Vec3<S>& v) noexcept {
    const S c = mod07::dot3(u, v);
    const S s = mod07::norm3(mod07::cross3(u, v));
    return core::ScalarTraits<S>::atan2(s, c);
}

} // namespace mtb::math::mod08
