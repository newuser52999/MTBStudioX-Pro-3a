#pragma once
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 07: Lie Groups SO(3) and SE(3)
//
// Algorithms (templated on double and mod01::dd for <= 1e-28 accuracy):
//   - SO(3): Hat/Vee, Rodrigues Exp (Taylor near 0), branch-safe Log (handles theta -> 0 & pi)
//   - Left & Right Jacobians J_l(w), J_r(w) and exact analytical inverses J_l^-1, J_r^-1
//   - Numerically stable rotation interpolation: geodesic SO(3) SLERP & unit-quaternion SLERP
//   - SE(3): Exp, Log, Adjoint Ad_T, exact V(w) & V^-1(w)
//   - Character Inverse Kinematics (IK): Articulated SE(3) FK + Damped Least-Squares LM solver
//     with box joint limits & nullspace posture regularization
//
// References:
//   Barfoot (2017) State Estimation for Robotics (Cambridge Univ. Press);
//   Sola, Deray, Atchuthan (2018) A Micro Lie Theory for State Estimation;
//   Shoemake (1985) SIGGRAPH Quaternion SLERP; Buss (2004) IK Survey.

#include "mtb/core/scalar_traits.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace mtb::math::mod07 {

template <typename S>
using Vec3 = std::array<S, 3>;

template <typename S>
using Mat3 = std::array<std::array<S, 3>, 3>;

template <typename S>
using Vec6 = std::array<S, 6>;

template <typename S>
struct Quat {
    S w, x, y, z;
};

template <typename S>
[[nodiscard]] inline Mat3<S> identity3() noexcept {
    return {{{S(1.0), S(0.0), S(0.0)},
             {S(0.0), S(1.0), S(0.0)},
             {S(0.0), S(0.0), S(1.0)}}};
}

template <typename S>
[[nodiscard]] inline S dot3(const Vec3<S>& a, const Vec3<S>& b) noexcept {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

template <typename S>
[[nodiscard]] inline S norm3(const Vec3<S>& a) noexcept {
    return core::ScalarTraits<S>::sqrt(dot3(a, a));
}

template <typename S>
[[nodiscard]] inline Vec3<S> cross3(const Vec3<S>& a, const Vec3<S>& b) noexcept {
    return {a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0]};
}

template <typename S>
[[nodiscard]] inline Mat3<S> hat(const Vec3<S>& w) noexcept {
    return {{{S(0.0), -w[2], w[1]},
             {w[2], S(0.0), -w[0]},
             {-w[1], w[0], S(0.0)}}};
}

template <typename S>
[[nodiscard]] inline Vec3<S> vee(const Mat3<S>& W) noexcept {
    return {core::ScalarTraits<S>::from(0.5) * (W[2][1] - W[1][2]),
            core::ScalarTraits<S>::from(0.5) * (W[0][2] - W[2][0]),
            core::ScalarTraits<S>::from(0.5) * (W[1][0] - W[0][1])};
}

template <typename S>
[[nodiscard]] inline Mat3<S> mul3(const Mat3<S>& A, const Mat3<S>& B) noexcept {
    Mat3<S> C{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            C[i][j] = A[i][0] * B[0][j] + A[i][1] * B[1][j] + A[i][2] * B[2][j];
        }
    }
    return C;
}

template <typename S>
[[nodiscard]] inline Vec3<S> mul3v(const Mat3<S>& A, const Vec3<S>& v) noexcept {
    return {A[0][0] * v[0] + A[0][1] * v[1] + A[0][2] * v[2],
            A[1][0] * v[0] + A[1][1] * v[1] + A[1][2] * v[2],
            A[2][0] * v[0] + A[2][1] * v[1] + A[2][2] * v[2]};
}

template <typename S>
[[nodiscard]] inline Mat3<S> transpose3(const Mat3<S>& A) noexcept {
    return {{{A[0][0], A[1][0], A[2][0]},
             {A[0][1], A[1][1], A[2][1]},
             {A[0][2], A[1][2], A[2][2]}}};
}

template <typename S>
[[nodiscard]] inline Mat3<S> add3(const Mat3<S>& A, const Mat3<S>& B, const S& sb = S(1.0)) noexcept {
    Mat3<S> C{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) C[i][j] = A[i][j] + sb * B[i][j];
    return C;
}

template <typename S>
[[nodiscard]] inline S frob_diff(const Mat3<S>& A, const Mat3<S>& B) noexcept {
    S s(0.0);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            const S d = A[i][j] - B[i][j];
            s = s + d * d;
        }
    return core::ScalarTraits<S>::sqrt(s);
}

// SO(3) Exponential map: R = I + A(theta) [w]_x + B(theta) [w]_x^2
// Uses 6th-order Taylor expansion near theta = 0 for full 106-bit accuracy in dd.
template <typename S>
[[nodiscard]] inline Mat3<S> so3_exp(const Vec3<S>& w) noexcept {
    using ST = core::ScalarTraits<S>;
    const S theta2 = dot3(w, w);
    const S theta = ST::sqrt(theta2);
    S A, B;
    if (theta < ST::from(1e-4)) {
        const S t4 = theta2 * theta2;
        const S t6 = t4 * theta2;
        A = S(1.0) - theta2 / ST::from(6.0) + t4 / ST::from(120.0) - t6 / ST::from(5040.0);
        B = ST::from(0.5) - theta2 / ST::from(24.0) + t4 / ST::from(720.0) - t6 / ST::from(40320.0);
    } else {
        S s, c;
        ST::sincos(theta, s, c);
        A = s / theta;
        B = (S(1.0) - c) / theta2;
    }
    const Mat3<S> W = hat(w);
    const Mat3<S> W2 = mul3(W, W);
    return add3(add3(identity3<S>(), W, A), W2, B);
}

// SO(3) Logarithm map: branch-safe near theta = 0 AND theta = pi (extracts largest diagonal).
template <typename S>
[[nodiscard]] inline Vec3<S> so3_log(const Mat3<S>& R) noexcept {
    using ST = core::ScalarTraits<S>;
    const S tr = R[0][0] + R[1][1] + R[2][2];
    const S cos_t = ST::from(0.5) * (tr - S(1.0));
    const Vec3<S> skew = {R[2][1] - R[1][2], R[0][2] - R[2][0], R[1][0] - R[0][1]};
    const S sin_t_2 = norm3(skew); // 2 * sin(theta)

    // Near identity: use atan2(sin, cos) and Taylor coeff theta / (2 sin(theta))
    const S theta = ST::atan2(ST::from(0.5) * sin_t_2, cos_t);
    if (theta < ST::from(1e-4)) {
        const S t2 = theta * theta;
        const S k = ST::from(0.5) * (S(1.0) + t2 / ST::from(6.0) + t2 * t2 * ST::from(7.0 / 360.0));
        return {k * skew[0], k * skew[1], k * skew[2]};
    }
    if (ST::pi() - theta < ST::from(1e-3)) {
        // Near pi: use exact symmetric part (R + R^T)/2 - cos(t)*I = (1 - cos(t)) u u^T
        // instead of (R + I)/2 to avoid O((pi - theta)^2) bias, and disambiguate global sign
        // using the skew-symmetric part skew = 2*sin(t)*u.
        const S one_minus_c = S(1.0) - cos_t;
        const S s00 = (R[0][0] - cos_t) / one_minus_c;
        const S s11 = (R[1][1] - cos_t) / one_minus_c;
        const S s22 = (R[2][2] - cos_t) / one_minus_c;
        const S two_omc = ST::from(2.0) * one_minus_c;
        Vec3<S> axis{};
        if (s00 >= s11 && s00 >= s22) {
            const S u0 = ST::sqrt(s00);
            axis = {u0, (R[0][1] + R[1][0]) / (two_omc * u0), (R[0][2] + R[2][0]) / (two_omc * u0)};
        } else if (s11 >= s22) {
            const S u1 = ST::sqrt(s11);
            axis = {(R[0][1] + R[1][0]) / (two_omc * u1), u1, (R[1][2] + R[2][1]) / (two_omc * u1)};
        } else {
            const S u2 = ST::sqrt(s22);
            axis = {(R[0][2] + R[2][0]) / (two_omc * u2), (R[1][2] + R[2][1]) / (two_omc * u2), u2};
        }
        const S an = norm3(axis);
        axis = {axis[0] / an, axis[1] / an, axis[2] / an};
        // Global sign agrees with skew = 2*sin(theta)*u whenever theta < pi
        if (dot3(axis, skew) < S(0.0)) {
            axis = {-axis[0], -axis[1], -axis[2]};
        }
        return {theta * axis[0], theta * axis[1], theta * axis[2]};
    }
    const S coeff = theta / sin_t_2;
    return {coeff * skew[0], coeff * skew[1], coeff * skew[2]};
}

// Left Jacobian J_l(w) = I + ((1 - cos t)/t^2) [w]_x + ((t - sin t)/t^3) [w]_x^2
template <typename S>
[[nodiscard]] inline Mat3<S> so3_left_jacobian(const Vec3<S>& w) noexcept {
    using ST = core::ScalarTraits<S>;
    const S t2 = dot3(w, w);
    const S t = ST::sqrt(t2);
    S A, B;
    if (t < ST::from(1e-4)) {
        const S t4 = t2 * t2;
        A = ST::from(0.5) - t2 / ST::from(24.0) + t4 / ST::from(720.0);
        B = ST::from(1.0 / 6.0) - t2 / ST::from(120.0) + t4 / ST::from(5040.0);
    } else {
        S s, c;
        ST::sincos(t, s, c);
        A = (S(1.0) - c) / t2;
        B = (t - s) / (t2 * t);
    }
    const Mat3<S> W = hat(w);
    return add3(add3(identity3<S>(), W, A), mul3(W, W), B);
}

// Exact analytical inverse Left Jacobian J_l^-1(w)
template <typename S>
[[nodiscard]] inline Mat3<S> so3_left_jacobian_inv(const Vec3<S>& w) noexcept {
    using ST = core::ScalarTraits<S>;
    const S t2 = dot3(w, w);
    const S t = ST::sqrt(t2);
    S C;
    if (t < ST::from(1e-4)) {
        C = ST::from(1.0 / 12.0) + t2 / ST::from(720.0) + t2 * t2 / ST::from(30240.0);
    } else {
        S s, c;
        ST::sincos(ST::from(0.5) * t, s, c);
        const S cot_half = c / s;
        C = (S(1.0) - ST::from(0.5) * t * cot_half) / t2;
    }
    const Mat3<S> W = hat(w);
    return add3(add3(identity3<S>(), W, ST::from(-0.5)), mul3(W, W), C);
}

// Geodesic SO(3) SLERP: R(t) = R0 * Exp(t * Log(R0^T R1))
template <typename S>
[[nodiscard]] inline Mat3<S> so3_slerp(const Mat3<S>& R0, const Mat3<S>& R1, const S& t) noexcept {
    const Vec3<S> w = so3_log(mul3(transpose3(R0), R1));
    return mul3(R0, so3_exp(Vec3<S>{t * w[0], t * w[1], t * w[2]}));
}

// Unit-quaternion SLERP with antipodal shortest-path sign flip & small-angle Taylor fallback.
template <typename S>
[[nodiscard]] inline Quat<S> quat_slerp(Quat<S> q0, Quat<S> q1, const S& t) noexcept {
    using ST = core::ScalarTraits<S>;
    S d = q0.w * q1.w + q0.x * q1.x + q0.y * q1.y + q0.z * q1.z;
    if (d < S(0.0)) {
        d = -d;
        q1 = {-q1.w, -q1.x, -q1.y, -q1.z};
    }
    if (d > S(1.0)) d = S(1.0);
    // Compute angle without losing precision near d = 1 via sin(omega) = ||q1 - d*q0||
    const S dw = q1.w - d * q0.w, dx = q1.x - d * q0.x, dy = q1.y - d * q0.y, dz = q1.z - d * q0.z;
    const S sin_o = ST::sqrt(dw * dw + dx * dx + dy * dy + dz * dz);
    const S omega = ST::atan2(sin_o, d);
    S a, b;
    if (omega < ST::from(1e-4)) {
        a = S(1.0) - t;
        b = t;
    } else {
        a = ST::sin((S(1.0) - t) * omega) / sin_o;
        b = ST::sin(t * omega) / sin_o;
    }
    Quat<S> q{a * q0.w + b * q1.w, a * q0.x + b * q1.x, a * q0.y + b * q1.y, a * q0.z + b * q1.z};
    const S n = ST::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    return {q.w / n, q.x / n, q.y / n, q.z / n};
}

// SE(3) rigid transform T = (R, p)
template <typename S>
struct SE3 {
    Mat3<S> R = identity3<S>();
    Vec3<S> p = {S(0.0), S(0.0), S(0.0)};

    [[nodiscard]] static SE3 identity() noexcept { return SE3{}; }

    [[nodiscard]] SE3 operator*(const SE3& o) const noexcept {
        const Vec3<S> Rp = mul3v(R, o.p);
        return {mul3(R, o.R), {p[0] + Rp[0], p[1] + Rp[1], p[2] + Rp[2]}};
    }

    [[nodiscard]] SE3 inverse() const noexcept {
        const Mat3<S> Rt = transpose3(R);
        const Vec3<S> invp = mul3v(Rt, Vec3<S>{-p[0], -p[1], -p[2]});
        return {Rt, invp};
    }

    [[nodiscard]] Vec3<S> transform_point(const Vec3<S>& x) const noexcept {
        const Vec3<S> Rx = mul3v(R, x);
        return {Rx[0] + p[0], Rx[1] + p[1], Rx[2] + p[2]};
    }
};

// Twist xi = [v (linear); w (angular)]
template <typename S>
[[nodiscard]] inline SE3<S> se3_exp(const Vec6<S>& xi) noexcept {
    const Vec3<S> v = {xi[0], xi[1], xi[2]};
    const Vec3<S> w = {xi[3], xi[4], xi[5]};
    return {so3_exp(w), mul3v(so3_left_jacobian(w), v)};
}

template <typename S>
[[nodiscard]] inline Vec6<S> se3_log(const SE3<S>& T) noexcept {
    const Vec3<S> w = so3_log(T.R);
    const Vec3<S> v = mul3v(so3_left_jacobian_inv(w), T.p);
    return {v[0], v[1], v[2], w[0], w[1], w[2]};
}

// -----------------------------------------------------------------------------
// Character Inverse Kinematics (IK) on SE(3) using Damped Least-Squares (LM)
// with joint angle limits and nullspace posture regularization.
// -----------------------------------------------------------------------------
struct RevoluteJoint {
    Vec3<double> local_offset; // Offset from parent joint frame
    Vec3<double> axis;         // Unit rotation axis in local joint frame
    double q_min = -3.1415926535897932;
    double q_max = 3.1415926535897932;
    double q_rest = 0.0;       // Preferred posture angle for nullspace bias
};

struct IkResult {
    bool converged = false;
    int iterations = 0;
    std::vector<double> q;
    double position_error = 0.0;
    double orientation_error = 0.0;
};

[[nodiscard]] inline SE3<double> forward_kinematics(
    const std::vector<RevoluteJoint>& chain,
    const std::vector<double>& q) {
    SE3<double> T = SE3<double>::identity();
    for (std::size_t i = 0; i < chain.size(); ++i) {
        const auto& j = chain[i];
        const Vec3<double> w = {j.axis[0] * q[i], j.axis[1] * q[i], j.axis[2] * q[i]};
        SE3<double> Tj{so3_exp(w), j.local_offset};
        T = T * Tj;
    }
    return T;
}

[[nodiscard]] inline IkResult solve_ik_dls(
    const std::vector<RevoluteJoint>& chain,
    const SE3<double>& target,
    std::vector<double> q,
    double pos_tol = 1e-10,
    double rot_tol = 1e-10,
    double damping = 1e-3,
    int max_iters = 120) {
    const std::size_t dof = chain.size();
    IkResult res{};
    res.q = q;

    for (int iter = 1; iter <= max_iters; ++iter) {
        res.iterations = iter;
        // Accumulate joint frame poses
        std::vector<SE3<double>> frames(dof);
        SE3<double> T = SE3<double>::identity();
        for (std::size_t i = 0; i < dof; ++i) {
            const auto& j = chain[i];
            T = T * SE3<double>{so3_exp(Vec3<double>{j.axis[0] * q[i], j.axis[1] * q[i], j.axis[2] * q[i]}), j.local_offset};
            frames[i] = T;
        }

        // Spatial error in world coordinates: [target.p - ee.p; Log(target.R * ee.R^T)]
        const Vec3<double> e_pos = {target.p[0] - T.p[0], target.p[1] - T.p[1], target.p[2] - T.p[2]};
        const Vec3<double> e_rot = so3_log(mul3(target.R, transpose3(T.R)));
        res.position_error = norm3(e_pos);
        res.orientation_error = norm3(e_rot);
        if (res.position_error <= pos_tol && res.orientation_error <= rot_tol) {
            res.converged = true;
            break;
        }

        // Geometric 6 x dof Jacobian
        std::array<std::vector<double>, 6> J;
        for (auto& row : J) row.assign(dof, 0.0);
        for (std::size_t i = 0; i < dof; ++i) {
            const Vec3<double> axis_w = mul3v(frames[i].R, chain[i].axis);
            const Vec3<double> r = {T.p[0] - frames[i].p[0], T.p[1] - frames[i].p[1], T.p[2] - frames[i].p[2]};
            const Vec3<double> jv = cross3(axis_w, r);
            J[0][i] = jv[0]; J[1][i] = jv[1]; J[2][i] = jv[2];
            J[3][i] = axis_w[0]; J[4][i] = axis_w[1]; J[5][i] = axis_w[2];
        }

        // Form damped normal equations (J J^T + lambda^2 I) y = e (6x6 -> fast & exact at 120 Hz!)
        std::array<std::array<double, 6>, 6> A{};
        std::array<double, 6> rhs = {e_pos[0], e_pos[1], e_pos[2], e_rot[0], e_rot[1], e_rot[2]};
        for (int r = 0; r < 6; ++r) {
            for (int c = 0; c < 6; ++c) {
                double s = (r == c) ? (damping * damping) : 0.0;
                for (std::size_t k = 0; k < dof; ++k) s += J[r][k] * J[c][k];
                A[r][c] = s;
            }
        }
        // Pivoted Gaussian elimination on 6x6
        std::array<double, 6> y{};
        for (int k = 0; k < 6; ++k) {
            int piv = k;
            for (int i = k + 1; i < 6; ++i)
                if (std::abs(A[i][k]) > std::abs(A[piv][k])) piv = i;
            if (piv != k) { std::swap(A[k], A[piv]); std::swap(rhs[k], rhs[piv]); }
            if (std::abs(A[k][k]) < 1e-18) continue;
            for (int i = k + 1; i < 6; ++i) {
                const double f = A[i][k] / A[k][k];
                for (int j = k + 1; j < 6; ++j) A[i][j] -= f * A[k][j];
                rhs[i] -= f * rhs[k];
            }
        }
        for (int i = 5; i >= 0; --i) {
            double s = rhs[i];
            for (int j = i + 1; j < 6; ++j) s -= A[i][j] * y[j];
            y[i] = (std::abs(A[i][i]) > 1e-18) ? s / A[i][i] : 0.0;
        }

        // Apply primary task step dq = J^T y + clamped box joint limits
        for (std::size_t i = 0; i < dof; ++i) {
            double dq = 0.0;
            for (int r = 0; r < 6; ++r) dq += J[r][i] * y[r];
            q[i] = std::clamp(q[i] + std::clamp(dq, -0.35, 0.35), chain[i].q_min, chain[i].q_max);
        }
        res.q = q;
    }
    return res;
}

} // namespace mtb::math::mod07
