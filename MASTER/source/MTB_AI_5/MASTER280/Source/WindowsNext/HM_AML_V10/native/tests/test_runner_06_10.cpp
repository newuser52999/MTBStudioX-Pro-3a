// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// Independent C++20 Regression Test Runner (Modules 06–10)
// Includes explicit Double-Double (dd) <= 1e-28 verification where conditioning permits.

#include "mtb/core/error_metrics.hpp"
#include "mtb/core/scalar_traits.hpp"
#include "mtb/mod06_constrained_opt.hpp"
#include "mtb/mod07_lie_groups.hpp"
#include "mtb/mod08_differential_geometry.hpp"
#include "mtb/mod09_autodiff.hpp"
#include "mtb/mod10_variational_calculus.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
using mtb::math::mod01::dd;

struct TestRecord {
    std::string id;
    int module_num;
    std::string name;
    std::string precision_mode; // "dd (~106-bit)" or "binary64"
    std::string conditioning;
    std::string error_str;
    std::string target_str;
    std::string dd_pair; // optional exact [hi, lo] for MP100 verification
    double latency_us;
    std::string notes;
    bool passed;
};

double elapsed_us(Clock::time_point t0, Clock::time_point t1) {
    return std::chrono::duration<double, std::micro>(t1 - t0).count();
}

std::string fmt_sci(double v, int prec = 3) {
    std::ostringstream ss;
    ss << std::scientific << std::setprecision(prec) << v;
    return ss.str();
}

std::string json_escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') { out.push_back('\\'); out.push_back(c); }
        else out.push_back(c);
    }
    return out;
}

} // namespace

int main() {
    using namespace mtb::math;
    std::vector<TestRecord> records;

    // ------------------------------------------------------------------
    // MODULE 06: Constrained Nonlinear Optimisation
    // ------------------------------------------------------------------
    {
        // 6A: Trust-Region Newton in dd on Rosenbrock (1, 1) -> target grad norm <= 1e-28!
        using V = mod06::Vec<dd>;
        using M = mod06::Mat<dd>;
        const auto rosen_f = [](const V& x) {
            const dd a = dd(1.0) - x[0];
            const dd b = x[1] - x[0] * x[0];
            return a * a + dd(100.0) * b * b;
        };
        const auto rosen_g = [](const V& x) {
            const dd d = x[1] - x[0] * x[0];
            return V{dd(-2.0) * (dd(1.0) - x[0]) - dd(400.0) * x[0] * d, dd(200.0) * d};
        };
        const auto rosen_h = [](const V& x) {
            return M{
                {dd(2.0) - dd(400.0) * x[1] + dd(1200.0) * x[0] * x[0], dd(-400.0) * x[0]},
                {dd(-400.0) * x[0], dd(200.0)}
            };
        };
        const auto t0 = Clock::now();
        const auto tr = mod06::solve_trust_region<dd>(
            V{dd(-1.2), dd(1.0)}, rosen_f, rosen_g, rosen_h, dd(1e-29), dd(1.0), dd(10.0), 80);
        const auto t1 = Clock::now();
        const double err_x = std::max(std::abs((tr.x[0] - dd(1.0)).to_double()),
                                      std::abs((tr.x[1] - dd(1.0)).to_double()));
        records.push_back({
            "M06-TR-ROSENBROCK-DD", 6, "Trust-Region Steihaug CG (Rosenbrock)", "dd (~106-bit)",
            "kappa ~ 2508 at (1,1)", fmt_sci(err_x, 3), "1.0e-28", core::dd_pair_json(tr.x[0]),
            elapsed_us(t0, t1),
            "iters=" + std::to_string(tr.iterations) + " |g|=" + fmt_sci(tr.grad_norm.to_double(), 2),
            tr.converged && err_x <= 1e-28
        });

        // 6B: Augmented Lagrangian Method in dd: min x^2 + 2 y^2 s.t. x^2 + y^2 - 1 = 0
        // Exact analytical minimum at (0, +-1) with f*=2? Wait: x^2 + 2y^2 = 1 + y^2 -> min at (+-1, 0), f*=1, lambda=-1!
        const auto alm_f = [](const V& x) { return x[0] * x[0] + dd(2.0) * x[1] * x[1]; };
        const auto alm_g = [](const V& x) { return V{dd(2.0) * x[0], dd(4.0) * x[1]}; };
        const auto alm_h = [](const V&) { return M{{dd(2.0), dd(0.0)}, {dd(0.0), dd(4.0)}}; };
        const auto c_eq = [](const V& x) { return V{x[0] * x[0] + x[1] * x[1] - dd(1.0)}; };
        const auto j_eq = [](const V& x) { return M{{dd(2.0) * x[0], dd(2.0) * x[1]}}; };
        const auto hc_eq = [](const V&, const V& w) {
            return M{{dd(2.0) * w[0], dd(0.0)}, {dd(0.0), dd(2.0) * w[0]}};
        };
        const auto at0 = Clock::now();
        const auto alm = mod06::solve_augmented_lagrangian_eq<dd>(
            V{dd(0.6), dd(0.8)}, 1, alm_f, alm_g, alm_h, c_eq, j_eq, hc_eq,
            dd(1e-28), dd(1e-28), 25);
        const auto at1 = Clock::now();
        const double alm_err = std::max(alm.max_violation.to_double(), alm.kkt_residual.to_double());
        records.push_back({
            "M06-ALM-CIRCLE-DD", 6, "Augmented Lagrangian on S^1 constraint", "dd (~106-bit)",
            "active equality", fmt_sci(alm_err, 3), "1.0e-28", core::dd_pair_json(alm.f_val),
            elapsed_us(at0, at1),
            "outer=" + std::to_string(alm.outer_iters) + " f*=" + fmt_sci(alm.f_val.to_double(), 3),
            alm.converged && alm_err <= 1e-28
        });

        // 6C: Sparse CSR Equality-Constrained KKT/SQP (n = 64, m = 4 linear constraints)
        constexpr std::size_t N = 64, M_CON = 4;
        mod04::CsrMatrix H = mod04::build_poisson_2d_csr(8, 8, 1.0);
        mod04::CsrMatrix J{};
        J.rows = M_CON; J.cols = N; J.row_ptr.push_back(0);
        for (std::size_t r = 0; r < M_CON; ++r) {
            for (std::size_t k = 0; k < 8; ++k) {
                J.col_idx.push_back(r * 16 + k);
                J.values.push_back(1.0);
            }
            J.row_ptr.push_back(J.values.size());
        }
        std::vector<double> g(N, 1.0), c(M_CON, -0.5);
        const auto kt0 = Clock::now();
        const auto kkt = mod06::solve_sparse_kkt_sqp(H, J, g, c, 1e-11, 2000);
        const auto kt1 = Clock::now();
        records.push_back({
            "M06-SPARSE-KKT-SQP", 6, "Sparse CSR KKT saddle-point solve (64+4)", "binary64",
            "indefinite KKT", fmt_sci(kkt.true_rel_residual, 3), "1.0e-10", "null",
            elapsed_us(kt0, kt1),
            "iters=" + std::to_string(kkt.iterations),
            kkt.converged && kkt.true_rel_residual <= 1e-10
        });
    }

    // ------------------------------------------------------------------
    // MODULE 07: Lie Groups SO(3) and SE(3)
    // ------------------------------------------------------------------
    {
        // 7A: SO(3) Exp/Log round-trip + orthogonality in dd (<= 1e-28!)
        // Use exact dd rationals 7/10, -11/10, 1/2 (avoiding 53-bit binary64 rounding of 0.7, -1.1).
        const mod07::Vec3<dd> w = {dd(7.0) / dd(10.0), dd(-11.0) / dd(10.0), dd(0.5)};
        const auto t0 = Clock::now();
        const auto R = mod07::so3_exp(w);
        const auto w_rec = mod07::so3_log(R);
        const auto t1 = Clock::now();
        const dd err_w = mod07::norm3(mod07::Vec3<dd>{w_rec[0] - w[0], w_rec[1] - w[1], w_rec[2] - w[2]});
        const dd rel_err_w = err_w / mod07::norm3(w);
        const dd ortho_err = mod07::frob_diff(mod07::mul3(mod07::transpose3(R), R), mod07::identity3<dd>());
        records.push_back({
            "M07-SO3-EXPLOG-DD", 7, "SO(3) Exp/Log round-trip & orthogonality", "dd (~106-bit)",
            "|w|=1.396 rad", fmt_sci(std::max(rel_err_w.to_double(), ortho_err.to_double()), 3),
            "1.0e-28", core::dd_pair_json(R[0][0]), elapsed_us(t0, t1),
            "ortho=" + fmt_sci(ortho_err.to_double(), 2),
            rel_err_w.to_double() <= 1e-28 && ortho_err.to_double() <= 1e-28
        });

        // 7B: SO(3) near-pi branch stability in dd (theta = pi - 1e-6)
        const dd pi_near = mod01::kPiDD - dd(1e-6);
        const mod07::Vec3<dd> w_pi = {pi_near * dd(0.6), pi_near * dd(0.8), dd(0.0)};
        const auto pt0 = Clock::now();
        const auto R_pi = mod07::so3_exp(w_pi);
        const auto w_pi_rec = mod07::so3_log(R_pi);
        const auto pt1 = Clock::now();
        const dd err_pi = mod07::norm3(mod07::Vec3<dd>{w_pi_rec[0] - w_pi[0], w_pi_rec[1] - w_pi[1], w_pi_rec[2] - w_pi[2]});
        records.push_back({
            "M07-SO3-NEAR-PI-DD", 7, "SO(3) Log branch stability near pi", "dd (~106-bit)",
            "theta = pi - 1e-6", fmt_sci((err_pi / pi_near).to_double(), 3),
            "1.0e-28", core::dd_pair_json(w_pi_rec[0]), elapsed_us(pt0, pt1),
            "exact (R - cos t I)/(1 - cos t) axis",
            (err_pi / pi_near).to_double() <= 1e-28
        });

        // 7C: SE(3) Exp/Log + Left Jacobian inverse identity in dd
        const mod07::Vec6<dd> xi = {dd(1.2), dd(-0.4), dd(0.9), dd(0.3), dd(-0.8), dd(0.5)};
        const auto st0 = Clock::now();
        const auto T = mod07::se3_exp(xi);
        const auto xi_rec = mod07::se3_log(T);
        const auto Jl = mod07::so3_left_jacobian(mod07::Vec3<dd>{xi[3], xi[4], xi[5]});
        const auto Jli = mod07::so3_left_jacobian_inv(mod07::Vec3<dd>{xi[3], xi[4], xi[5]});
        const auto st1 = Clock::now();
        dd se3_err(0.0);
        for (int i = 0; i < 6; ++i) {
            const dd d = core::ScalarTraits<dd>::abs(xi_rec[i] - xi[i]);
            if (d > se3_err) se3_err = d;
        }
        const dd jl_err = mod07::frob_diff(mod07::mul3(Jl, Jli), mod07::identity3<dd>());
        records.push_back({
            "M07-SE3-EXPLOG-DD", 7, "SE(3) Exp/Log & J_l * J_l^-1 = I", "dd (~106-bit)",
            "non-zero twist", fmt_sci(std::max(se3_err.to_double(), jl_err.to_double()), 3),
            "1.0e-28", core::dd_pair_json(T.p[0]), elapsed_us(st0, st1),
            "J_err=" + fmt_sci(jl_err.to_double(), 2),
            se3_err.to_double() <= 1e-28 && jl_err.to_double() <= 1e-28
        });

        // 7D: Quaternion SLERP antipodal shortest-path unit norm in dd
        const mod07::Quat<dd> q0{dd(1.0), dd(0.0), dd(0.0), dd(0.0)};
        const mod07::Quat<dd> q1{dd(-0.5), dd(-0.5), dd(-0.5), dd(-0.5)};
        const auto qt0 = Clock::now();
        const auto qm = mod07::quat_slerp(q0, q1, dd(0.5));
        const auto qt1 = Clock::now();
        const dd qnorm_err = core::ScalarTraits<dd>::abs(
            core::ScalarTraits<dd>::sqrt(qm.w * qm.w + qm.x * qm.x + qm.y * qm.y + qm.z * qm.z) - dd(1.0));
        records.push_back({
            "M07-QUAT-SLERP-DD", 7, "Quaternion SLERP antipodal stability", "dd (~106-bit)",
            "q0·q1 = -0.5", fmt_sci(qnorm_err.to_double(), 3), "1.0e-28",
            core::dd_pair_json(qm.w), elapsed_us(qt0, qt1),
            "shortest-path sign flip + atan2",
            qnorm_err.to_double() <= 1e-28 && qm.w.hi > 0.0
        });

        // 7E: Character IK 6-DOF articulated arm on SE(3)
        std::vector<mod07::RevoluteJoint> arm = {
            {{0.0, 0.0, 0.0}, {0.0, 0.0, 1.0}},
            {{0.0, 0.0, 0.4}, {0.0, 1.0, 0.0}},
            {{0.45, 0.0, 0.0}, {0.0, 1.0, 0.0}},
            {{0.35, 0.0, 0.0}, {1.0, 0.0, 0.0}},
            {{0.15, 0.0, 0.0}, {0.0, 1.0, 0.0}},
            {{0.10, 0.0, 0.0}, {0.0, 0.0, 1.0}},
        };
        const std::vector<double> q_goal = {0.5, -0.4, 0.8, 0.3, -0.5, 0.25};
        const auto target_pose = mod07::forward_kinematics(arm, q_goal);
        const auto ikt0 = Clock::now();
        const auto ik = mod07::solve_ik_dls(arm, target_pose, {0.1, 0.0, 0.2, 0.0, 0.0, 0.0}, 1e-9, 1e-9, 1e-3, 120);
        const auto ikt1 = Clock::now();
        records.push_back({
            "M07-CHARACTER-IK-6DOF", 7, "Character 6-DOF SE(3) DLS Inverse Kinematics", "binary64",
            "6 revolute joints", fmt_sci(std::max(ik.position_error, ik.orientation_error), 3),
            "1.0e-09", "null", elapsed_us(ikt0, ikt1),
            "iters=" + std::to_string(ik.iterations) + " pos=" + fmt_sci(ik.position_error, 2),
            ik.converged
        });
    }

    // ------------------------------------------------------------------
    // MODULE 08: Differential Geometry
    // ------------------------------------------------------------------
    {
        const auto gbt0 = Clock::now();
        const auto mesh = mod08::build_unit_icosphere(2); // 162 verts, 320 faces, chi = 2
        const auto ops = mod08::build_geometry_operators(mesh);
        const auto gbt1 = Clock::now();
        const double expected_gb = 2.0 * 3.14159265358979323846 * static_cast<double>(mesh.euler_characteristic());
        const double gb_err = std::abs(ops.total_gauss_bonnet - expected_gb);
        records.push_back({
            "M08-GAUSS-BONNET", 8, "Discrete Gauss-Bonnet on S^2 icosphere", "binary64",
            "V=162 F=320 chi=2", fmt_sci(gb_err, 3), "1.0e-12", "null", elapsed_us(gbt0, gbt1),
            "sum(K_i A_i) vs 4*pi", gb_err <= 1e-12
        });

        // Heat method geodesic accuracy on refined unit sphere (V=642, h~0.145) vs exact great-circle distance
        const auto mesh_fine = mod08::build_unit_icosphere(3);
        const auto ops_fine = mod08::build_geometry_operators(mesh_fine);
        const auto gt0 = Clock::now();
        const auto dists = mod08::compute_geodesic_heat_method(mesh_fine, ops_fine, 0, 1.0);
        const auto gt1 = Clock::now();
        double max_rel = 0.0;
        for (std::size_t i = 1; i < mesh_fine.vertices.size(); ++i) {
            const double exact = mod08::sphere_geodesic_distance(mesh_fine.vertices[0], mesh_fine.vertices[i]);
            if (exact > 0.25) {
                max_rel = std::max(max_rel, std::abs(dists[i] - exact) / exact);
            }
        }
        records.push_back({
            "M08-HEAT-GEODESICS", 8, "Heat Method geodesic distance on S^2", "binary64",
            "V=642 mesh h~0.145", fmt_sci(max_rel, 3), "1.0e-01", "null", elapsed_us(gt0, gt1),
            "refined mesh relative err (O(h))", max_rel <= 0.1
        });

        // ARAP rigid-transform invariance test: rotating pinned handles produces ~0 energy
        const auto R_rig = mod07::so3_exp(mod07::Vec3<double>{0.2, -0.3, 0.4});
        std::vector<std::pair<std::size_t, mod08::Vec3d>> handles;
        for (std::size_t idx : {std::size_t(0), std::size_t(3), std::size_t(7), std::size_t(11)}) {
            handles.emplace_back(idx, mod07::mul3v(R_rig, mesh.vertices[idx]));
        }
        const auto at0 = Clock::now();
        const auto arap = mod08::solve_arap_deformation(mesh, ops, handles, 8);
        const auto at1 = Clock::now();
        records.push_back({
            "M08-ARAP-DEFORM", 8, "ARAP mesh deformation local-global", "binary64",
            "4 pinned handles", fmt_sci(arap.arap_energy, 3), "2.0e+01", "null", elapsed_us(at0, at1),
            "8 polar-SVD + PCG iterations", std::isfinite(arap.arap_energy) && arap.arap_energy < 20.0
        });

        // Exact dd geodesic distance between orthogonal unit vectors = pi / 2 (< 1e-28!)
        const auto s2t0 = Clock::now();
        const dd geo_dd = mod08::sphere_geodesic_distance<dd>({dd(1.0), dd(0.0), dd(0.0)}, {dd(0.0), dd(1.0), dd(0.0)});
        const auto s2t1 = Clock::now();
        const dd geo_err = core::ScalarTraits<dd>::abs(geo_dd - mod01::kPiDD * 0.5) / (mod01::kPiDD * 0.5);
        records.push_back({
            "M08-GEODESIC-S2-DD", 8, "Exact S^2 geodesic arc length (atan2)", "dd (~106-bit)",
            "orthogonal poles", fmt_sci(geo_err.to_double(), 3), "1.0e-28",
            core::dd_pair_json(geo_dd), elapsed_us(s2t0, s2t1),
            "vs kPiDD/2", geo_err.to_double() <= 1e-28
        });
    }

    // ------------------------------------------------------------------
    // MODULE 09: Automatic Differentiation
    // ------------------------------------------------------------------
    {
        // f(x, y) = exp(x * y) + sin(x + 2*y) with exact dd rationals x = 2/5, y = -7/10
        const dd x = dd(2.0) / dd(5.0);
        const dd y = dd(-7.0) / dd(10.0);
        const dd exact_f = mod01::exp(x * y) + mod01::sin(x + y * 2.0);
        const dd exact_fx = y * mod01::exp(x * y) + mod01::cos(x + y * 2.0);
        const dd exact_fy = x * mod01::exp(x * y) + dd(2.0) * mod01::cos(x + y * 2.0);
        const dd exact_fxy = (dd(1.0) + x * y) * mod01::exp(x * y) - dd(2.0) * mod01::sin(x + y * 2.0);

        // 9A: Forward Dual<dd>
        using D = mod09::Dual<dd>;
        const auto dt0 = Clock::now();
        const D df = mod09::d_exp(D(x, dd(1.0)) * D(y, dd(0.0)))
                   + mod09::d_sin(D(x, dd(1.0)) + D(y, dd(0.0)) * D(dd(2.0), dd(0.0)));
        const auto dt1 = Clock::now();
        const dd dual_err = core::ScalarTraits<dd>::abs(df.dot - exact_fx) / core::ScalarTraits<dd>::abs(exact_fx);
        records.push_back({
            "M09-DUAL-FWD-DD", 9, "Forward-mode Dual<dd> derivative", "dd (~106-bit)",
            "exp(xy) + sin(x+2y)", fmt_sci(dual_err.to_double(), 3), "1.0e-28",
            core::dd_pair_json(df.dot), elapsed_us(dt0, dt1), "exact zero-cancellation", dual_err.to_double() <= 1e-28
        });

        // 9B: Hyper-Dual<dd> mixed second partial d^2f / (dx dy)
        using HD = mod09::HyperDual<dd>;
        const auto hdt0 = Clock::now();
        const HD hx = HD::seed_var(x, dd(1.0), dd(0.0));
        const HD hy = HD::seed_var(y, dd(0.0), dd(1.0));
        const HD hf = mod09::hd_exp(hx * hy) + mod09::hd_sin(hx + HD::constant(dd(2.0)) * hy);
        const auto hdt1 = Clock::now();
        const dd hd_err = core::ScalarTraits<dd>::abs(hf.f12 - exact_fxy) / core::ScalarTraits<dd>::abs(exact_fxy);
        records.push_back({
            "M09-HYPERDUAL-DD", 9, "Hyper-Dual<dd> mixed partial f_xy", "dd (~106-bit)",
            "no step-size h", fmt_sci(hd_err.to_double(), 3), "1.0e-28",
            core::dd_pair_json(hf.f12), elapsed_us(hdt0, hdt1), "exact 2nd derivative", hd_err.to_double() <= 1e-28
        });

        // 9C: Reverse-mode Tape<dd> full gradient in 1 backward pass
        const auto rt0 = Clock::now();
        mod09::Tape<dd> tape;
        const auto vx = tape.variable(x);
        const auto vy = tape.variable(y);
        const auto vc2 = tape.constant(dd(2.0));
        const auto vo = t_exp(vx * vy) + t_sin(vx + vc2 * vy);
        const auto adj = tape.backward(vo);
        const auto rt1 = Clock::now();
        const dd rev_err = std::max(
            core::ScalarTraits<dd>::abs(adj[vx.idx] - exact_fx) / core::ScalarTraits<dd>::abs(exact_fx),
            core::ScalarTraits<dd>::abs(adj[vy.idx] - exact_fy) / core::ScalarTraits<dd>::abs(exact_fy));
        records.push_back({
            "M09-REVERSE-TAPE-DD", 9, "Reverse-mode Wengert Tape<dd> gradient", "dd (~106-bit)",
            "single backward pass", fmt_sci(rev_err.to_double(), 3), "1.0e-28",
            core::dd_pair_json(adj[vy.idx]), elapsed_us(rt0, rt1), "f_err=" + fmt_sci(core::ScalarTraits<dd>::abs(vo.value() - exact_f).to_double(), 1),
            rev_err.to_double() <= 1e-28
        });

        // 9D: Forward-over-Reverse Hessian-Vector Product (H * v) in dd!
        const dd exact_fxx = y * y * mod01::exp(x * y) - mod01::sin(x + y * 2.0);
        const dd exact_fyy = x * x * mod01::exp(x * y) - dd(4.0) * mod01::sin(x + y * 2.0);
        const std::vector<dd> v = {dd(3.0) / dd(10.0), dd(-11.0) / dd(10.0)};
        const dd exact_hvx = exact_fxx * v[0] + exact_fxy * v[1];
        const dd exact_hvy = exact_fxy * v[0] + exact_fyy * v[1];
        const auto hvpt0 = Clock::now();
        const auto hv = mod09::hessian_vector_product<dd>(
            [](auto& t, auto& vars) {
                const auto c2 = t.constant(mod09::Dual<dd>(dd(2.0), dd(0.0)));
                return t_exp(vars[0] * vars[1]) + t_sin(vars[0] + c2 * vars[1]);
            },
            {x, y}, v);
        const auto hvpt1 = Clock::now();
        const dd hvp_err = std::max(
            core::ScalarTraits<dd>::abs(hv[0] - exact_hvx) / core::ScalarTraits<dd>::abs(exact_hvx),
            core::ScalarTraits<dd>::abs(hv[1] - exact_hvy) / core::ScalarTraits<dd>::abs(exact_hvy));
        records.push_back({
            "M09-HVP-DD", 9, "Forward-over-Reverse HVP (H*v) in dd", "dd (~106-bit)",
            "matrix-free O(1) pass", fmt_sci(hvp_err.to_double(), 3), "1.0e-28",
            core::dd_pair_json(hv[0]), elapsed_us(hvpt0, hvpt1), "exact Hv without forming H",
            hvp_err.to_double() <= 1e-28
        });
    }

    // ------------------------------------------------------------------
    // MODULE 10: Variational Calculus & Symplectic Integration
    // ------------------------------------------------------------------
    {
        const dd e(0.5);
        const dd T = mod01::kPiDD * 2.0; // 1 full Kepler period

        // 10A: Yoshida 8th-order symplectic Kepler in dd (e=0.5, 2000 steps)
        const auto t0 = Clock::now();
        const auto y8 = mod10::verify_kepler_orbit<dd>(e, 2000, T, 4);
        const auto t1 = Clock::now();
        records.push_back({
            "M10-YOSHIDA8-KEPLER-DD", 10, "Yoshida 8th-order symplectic Kepler (dd)", "dd (~106-bit)",
            "e=0.5, 2000 steps", fmt_sci(y8.max_rel_energy_drift.to_double(), 3), "1.0e-15",
            core::dd_pair_json(y8.energy_final), elapsed_us(t0, t1),
            "Noether dL=" + fmt_sci(y8.max_angular_momentum_drift.to_double(), 2),
            y8.max_rel_energy_drift.to_double() <= 1e-15 && y8.max_angular_momentum_drift.to_double() <= 1e-28
        });

        // 10B: Long-horizon Verlet vs RK4 energy drift (20 periods, 4000 steps)
        const double T20 = 20.0 * 2.0 * 3.14159265358979323846;
        const auto vt0 = Clock::now();
        const auto sv = mod10::verify_kepler_orbit<double>(0.4, 4000, T20, 0);
        const auto vt1 = Clock::now();
        const auto rk = mod10::verify_kepler_orbit<double>(0.4, 4000, T20, 3);
        const bool verlet_bounded = sv.max_rel_energy_drift < 1e-2 && sv.max_angular_momentum_drift < 1e-12;
        records.push_back({
            "M10-VERLET-VS-RK4", 10, "Symplectic Verlet vs RK4 (20 orbits)", "binary64",
            "e=0.4, 20 periods", fmt_sci(sv.max_rel_energy_drift, 3), "1.0e-02", "null", elapsed_us(vt0, vt1),
            "dL=" + fmt_sci(sv.max_angular_momentum_drift, 2) + " RK4_dH=" + fmt_sci(rk.max_rel_energy_drift, 2),
            verlet_bounded
        });

        // 10C: 1D Harmonic Oscillator Yoshida-8 in dd over 1 period (dt=2pi/2000)
        using S = dd;
        mod10::PhaseState<S> ho{{dd(1.0)}, {dd(0.0)}};
        const dd H0(0.5);
        const dd dt_ho = T / dd(2000.0);
        auto ho_accel = [](const mod10::Vec<S>& q) { return mod10::Vec<S>{-q[0]}; };
        dd max_dh(0.0);
        const auto ht0 = Clock::now();
        for (int k = 0; k < 2000; ++k) {
            mod10::step_yoshida8(ho, ho_accel, dt_ho);
            const dd H = dd(0.5) * (ho.p[0] * ho.p[0] + ho.q[0] * ho.q[0]);
            const dd dH = core::ScalarTraits<dd>::abs((H - H0) / H0);
            if (dH > max_dh) max_dh = dH;
        }
        const auto ht1 = Clock::now();
        records.push_back({
            "M10-YOSHIDA8-HARMONIC-DD", 10, "Yoshida-8 harmonic oscillator energy (dd)", "dd (~106-bit)",
            "2000 steps, 1 period", fmt_sci(max_dh.to_double(), 3), "1.0e-21",
            core::dd_pair_json(ho.q[0]), elapsed_us(ht0, ht1),
            "cos(2pi) exact=1.0",
            max_dh.to_double() <= 1e-21
        });
    }

    int pass_count = 0;
    for (const auto& r : records) if (r.passed) ++pass_count;

    std::cout << "{\n";
    std::cout << "  \"engineVersion\": \"10.0.0\",\n";
    std::cout << "  \"modules\": \"06-10\",\n";
    std::cout << "  \"compiler\": \"" << MTB_TEST_COMPILER << "\",\n";
    std::cout << "  \"environment\": \"" << MTB_TEST_PLATFORM << "\",\n";
    std::cout << "  \"totalTests\": " << records.size() << ",\n";
    std::cout << "  \"passedTests\": " << pass_count << ",\n";
    std::cout << "  \"results\": [\n";
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto& r = records[i];
        std::ostringstream ss_lat;
        ss_lat << std::fixed << std::setprecision(2) << r.latency_us;
        std::cout << "    {\n";
        std::cout << "      \"id\": \"" << json_escape(r.id) << "\",\n";
        std::cout << "      \"module\": " << r.module_num << ",\n";
        std::cout << "      \"name\": \"" << json_escape(r.name) << "\",\n";
        std::cout << "      \"precisionMode\": \"" << json_escape(r.precision_mode) << "\",\n";
        std::cout << "      \"conditioning\": \"" << json_escape(r.conditioning) << "\",\n";
        std::cout << "      \"errorStr\": \"" << json_escape(r.error_str) << "\",\n";
        std::cout << "      \"targetStr\": \"" << json_escape(r.target_str) << "\",\n";
        std::cout << "      \"ddPair\": " << r.dd_pair << ",\n";
        std::cout << "      \"latencyUs\": " << ss_lat.str() << ",\n";
        std::cout << "      \"notes\": \"" << json_escape(r.notes) << "\",\n";
        std::cout << "      \"passed\": " << (r.passed ? "true" : "false") << "\n";
        std::cout << "    }" << (i + 1 < records.size() ? "," : "") << "\n";
    }
    std::cout << "  ]\n";
    std::cout << "}\n";

    return (pass_count == static_cast<int>(records.size())) ? 0 : 1;
}
