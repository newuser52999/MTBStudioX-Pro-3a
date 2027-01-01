#pragma once
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// MODULE 09: Automatic Differentiation (Forward, Hyper-Dual, Reverse, HVP)
//
// Algorithms (templated on double and mod01::dd for <= 1e-28 accuracy):
//   - Forward-mode Dual numbers: exact directional derivative f(x) + (grad f · v) eps
//   - Nested Hyper-Dual numbers: cancellation-free exact 2nd/mixed partial derivatives
//   - Reverse-mode Wengert Tape AD: exact full gradient in O(1) backward pass
//   - Exact Forward-over-Reverse Hessian-Vector Product (H * v) without forming H
//
// References:
//   Griewank & Walther (2008) Evaluating Derivatives, 2nd Ed. (SIAM);
//   Fike & Alonso (2011) Hyper-Dual Numbers for Exact Second Derivatives, AIAA.

#include "mtb/core/scalar_traits.hpp"

#include <cstddef>
#include <type_traits>
#include <vector>

namespace mtb::math::mod09 {

template <typename S>
struct Dual;

template <typename T>
struct is_dual : std::false_type {};

template <typename U>
struct is_dual<Dual<U>> : std::true_type {};

template <typename T>
inline constexpr bool is_dual_v = is_dual<T>::value;

template <typename S>
[[nodiscard]] constexpr S make_scalar(double v) noexcept {
    if constexpr (is_dual_v<S>) {
        using U = decltype(S{}.val);
        return S(core::ScalarTraits<U>::from(v), core::ScalarTraits<U>::from(0.0));
    } else {
        return core::ScalarTraits<S>::from(v);
    }
}

// -----------------------------------------------------------------------------
// Forward-mode Dual number: val + dot * eps,  eps^2 = 0
// -----------------------------------------------------------------------------
template <typename S>
struct Dual {
    S val = make_scalar<S>(0.0);
    S dot = make_scalar<S>(0.0);

    constexpr Dual() noexcept = default;
    constexpr explicit Dual(const S& v) noexcept : val(v), dot(make_scalar<S>(0.0)) {}
    constexpr Dual(const S& v, const S& d) noexcept : val(v), dot(d) {}

    [[nodiscard]] friend Dual operator+(const Dual& a, const Dual& b) noexcept {
        return {a.val + b.val, a.dot + b.dot};
    }
    [[nodiscard]] friend Dual operator-(const Dual& a, const Dual& b) noexcept {
        return {a.val - b.val, a.dot - b.dot};
    }
    [[nodiscard]] Dual operator-() const noexcept { return {-val, -dot}; }
    [[nodiscard]] friend Dual operator*(const Dual& a, const Dual& b) noexcept {
        return {a.val * b.val, a.dot * b.val + a.val * b.dot};
    }
    [[nodiscard]] friend Dual operator/(const Dual& a, const Dual& b) noexcept {
        const S inv = make_scalar<S>(1.0) / b.val;
        return {a.val * inv, (a.dot - (a.val * inv) * b.dot) * inv};
    }
};

template <typename S>
[[nodiscard]] inline Dual<S> d_sin(const Dual<S>& x) noexcept {
    S s, c;
    core::ScalarTraits<S>::sincos(x.val, s, c);
    return {s, c * x.dot};
}

template <typename S>
[[nodiscard]] inline Dual<S> d_cos(const Dual<S>& x) noexcept {
    S s, c;
    core::ScalarTraits<S>::sincos(x.val, s, c);
    return {c, -s * x.dot};
}

template <typename S>
[[nodiscard]] inline Dual<S> d_exp(const Dual<S>& x) noexcept {
    const S e = core::ScalarTraits<S>::exp(x.val);
    return {e, e * x.dot};
}

template <typename S>
[[nodiscard]] inline Dual<S> d_log(const Dual<S>& x) noexcept {
    return {core::ScalarTraits<S>::log(x.val), x.dot / x.val};
}

template <typename S>
[[nodiscard]] inline Dual<S> d_sqrt(const Dual<S>& x) noexcept {
    const S s = core::ScalarTraits<S>::sqrt(x.val);
    return {s, x.dot / (make_scalar<S>(2.0) * s)};
}

// -----------------------------------------------------------------------------
// Hyper-Dual number: f0 + f1*e1 + f2*e2 + f12*e1*e2,  e1^2 = e2^2 = 0
// Gives exact machine/dd-precision second derivatives with zero subtractive cancellation.
// -----------------------------------------------------------------------------
template <typename S>
struct HyperDual {
    S f0 = make_scalar<S>(0.0);
    S f1 = make_scalar<S>(0.0);
    S f2 = make_scalar<S>(0.0);
    S f12 = make_scalar<S>(0.0);

    [[nodiscard]] static HyperDual seed_var(const S& x, const S& d1, const S& d2) noexcept {
        return {x, d1, d2, make_scalar<S>(0.0)};
    }
    [[nodiscard]] static HyperDual constant(const S& c) noexcept {
        return {c, make_scalar<S>(0.0), make_scalar<S>(0.0), make_scalar<S>(0.0)};
    }

    [[nodiscard]] friend HyperDual operator+(const HyperDual& a, const HyperDual& b) noexcept {
        return {a.f0 + b.f0, a.f1 + b.f1, a.f2 + b.f2, a.f12 + b.f12};
    }
    [[nodiscard]] friend HyperDual operator-(const HyperDual& a, const HyperDual& b) noexcept {
        return {a.f0 - b.f0, a.f1 - b.f1, a.f2 - b.f2, a.f12 - b.f12};
    }
    [[nodiscard]] friend HyperDual operator*(const HyperDual& a, const HyperDual& b) noexcept {
        return {
            a.f0 * b.f0,
            a.f1 * b.f0 + a.f0 * b.f1,
            a.f2 * b.f0 + a.f0 * b.f2,
            a.f12 * b.f0 + a.f1 * b.f2 + a.f2 * b.f1 + a.f0 * b.f12
        };
    }
};

template <typename S>
[[nodiscard]] inline HyperDual<S> hd_exp(const HyperDual<S>& x) noexcept {
    const S e = core::ScalarTraits<S>::exp(x.f0);
    return {e, e * x.f1, e * x.f2, e * (x.f12 + x.f1 * x.f2)};
}

template <typename S>
[[nodiscard]] inline HyperDual<S> hd_sin(const HyperDual<S>& x) noexcept {
    S s, c;
    core::ScalarTraits<S>::sincos(x.f0, s, c);
    return {s, c * x.f1, c * x.f2, c * x.f12 - s * x.f1 * x.f2};
}

template <typename S>
[[nodiscard]] inline HyperDual<S> hd_cos(const HyperDual<S>& x) noexcept {
    S s, c;
    core::ScalarTraits<S>::sincos(x.f0, s, c);
    return {c, -s * x.f1, -s * x.f2, -s * x.f12 - c * x.f1 * x.f2};
}

// -----------------------------------------------------------------------------
// Reverse-mode AD Wengert Tape (templated on Scalar -> supports Dual<S> for HVP!)
// -----------------------------------------------------------------------------
template <typename S>
class Tape {
public:
    struct Node {
        S val = make_scalar<S>(0.0);
        S d0 = make_scalar<S>(0.0);
        S d1 = make_scalar<S>(0.0);
        std::size_t p0 = 0;
        std::size_t p1 = 0;
        int arity = 0;
    };

    struct Var {
        Tape* tape = nullptr;
        std::size_t idx = 0;
        [[nodiscard]] S value() const noexcept { return tape->nodes_[idx].val; }
    };

    void clear() { nodes_.clear(); }
    void reserve(std::size_t n) { nodes_.reserve(n); }

    [[nodiscard]] Var variable(const S& v) {
        const std::size_t id = nodes_.size();
        nodes_.push_back({v, make_scalar<S>(0.0), make_scalar<S>(0.0), 0, 0, 0});
        return {this, id};
    }

    [[nodiscard]] Var constant(const S& v) { return variable(v); }

    [[nodiscard]] std::vector<S> backward(const Var& output) const {
        std::vector<S> adj(nodes_.size(), make_scalar<S>(0.0));
        adj[output.idx] = make_scalar<S>(1.0);
        for (std::size_t i = nodes_.size(); i-- > 0;) {
            const Node& nd = nodes_[i];
            if (nd.arity >= 1) adj[nd.p0] = adj[nd.p0] + adj[i] * nd.d0;
            if (nd.arity >= 2) adj[nd.p1] = adj[nd.p1] + adj[i] * nd.d1;
        }
        return adj;
    }

    friend Var operator+(const Var& a, const Var& b) {
        Tape* t = a.tape;
        const std::size_t id = t->nodes_.size();
        const S one = make_scalar<S>(1.0);
        t->nodes_.push_back({t->nodes_[a.idx].val + t->nodes_[b.idx].val, one, one, a.idx, b.idx, 2});
        return {t, id};
    }
    friend Var operator-(const Var& a, const Var& b) {
        Tape* t = a.tape;
        const std::size_t id = t->nodes_.size();
        t->nodes_.push_back({
            t->nodes_[a.idx].val - t->nodes_[b.idx].val,
            make_scalar<S>(1.0),
            make_scalar<S>(-1.0),
            a.idx,
            b.idx,
            2
        });
        return {t, id};
    }
    friend Var operator*(const Var& a, const Var& b) {
        Tape* t = a.tape;
        const S av = t->nodes_[a.idx].val;
        const S bv = t->nodes_[b.idx].val;
        const std::size_t id = t->nodes_.size();
        t->nodes_.push_back({av * bv, bv, av, a.idx, b.idx, 2});
        return {t, id};
    }
    friend Var operator/(const Var& a, const Var& b) {
        Tape* t = a.tape;
        const S av = t->nodes_[a.idx].val;
        const S bv = t->nodes_[b.idx].val;
        const S inv = make_scalar<S>(1.0) / bv;
        const std::size_t id = t->nodes_.size();
        t->nodes_.push_back({av * inv, inv, -(av * inv) * inv, a.idx, b.idx, 2});
        return {t, id};
    }

    friend Var t_exp(const Var& a) {
        Tape* t = a.tape;
        const S ev = ad_exp(t->nodes_[a.idx].val);
        const std::size_t id = t->nodes_.size();
        t->nodes_.push_back({ev, ev, make_scalar<S>(0.0), a.idx, 0, 1});
        return {t, id};
    }
    friend Var t_sin(const Var& a) {
        Tape* t = a.tape;
        S s, c;
        ad_sincos(t->nodes_[a.idx].val, s, c);
        const std::size_t id = t->nodes_.size();
        t->nodes_.push_back({s, c, make_scalar<S>(0.0), a.idx, 0, 1});
        return {t, id};
    }
    friend Var t_cos(const Var& a) {
        Tape* t = a.tape;
        S s, c;
        ad_sincos(t->nodes_[a.idx].val, s, c);
        const std::size_t id = t->nodes_.size();
        t->nodes_.push_back({c, -s, make_scalar<S>(0.0), a.idx, 0, 1});
        return {t, id};
    }
    friend Var t_log(const Var& a) {
        Tape* t = a.tape;
        const S av = t->nodes_[a.idx].val;
        const std::size_t id = t->nodes_.size();
        t->nodes_.push_back({ad_log(av), make_scalar<S>(1.0) / av, make_scalar<S>(0.0), a.idx, 0, 1});
        return {t, id};
    }

private:
    std::vector<Node> nodes_;

    static S ad_exp(const S& x) noexcept {
        if constexpr (is_dual_v<S>) {
            return d_exp(x);
        } else {
            return core::ScalarTraits<S>::exp(x);
        }
    }
    static S ad_log(const S& x) noexcept {
        if constexpr (is_dual_v<S>) {
            return d_log(x);
        } else {
            return core::ScalarTraits<S>::log(x);
        }
    }
    static void ad_sincos(const S& x, S& s, S& c) noexcept {
        if constexpr (is_dual_v<S>) {
            s = d_sin(x);
            c = d_cos(x);
        } else {
            core::ScalarTraits<S>::sincos(x, s, c);
        }
    }
};

template <typename S>
[[nodiscard]] inline std::vector<S> hessian_vector_product(
    auto&& func_builder,
    const std::vector<S>& x,
    const std::vector<S>& v) {
    using D = Dual<S>;
    Tape<D> tape;
    std::vector<typename Tape<D>::Var> vars;
    vars.reserve(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        vars.push_back(tape.variable(D(x[i], v[i])));
    }
    const auto out = func_builder(tape, vars);
    const auto adj = tape.backward(out);
    std::vector<S> hv(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        hv[i] = adj[vars[i].idx].dot;
    }
    return hv;
}

} // namespace mtb::math::mod09
