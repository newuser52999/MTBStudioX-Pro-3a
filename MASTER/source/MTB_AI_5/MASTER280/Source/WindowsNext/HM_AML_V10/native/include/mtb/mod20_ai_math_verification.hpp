// SPDX-License-Identifier: Apache-2.0
// MTBStudioX V10. Adapted review implementation from supplied module 20.
#pragma once
#include "mtb/core/scalar_traits.hpp"
#include "mtb/mod02_interval.hpp"
#include "mtb/mod09_autodiff.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <unordered_set>
#include <vector>
namespace mtb::math::mod20 {
using core::ScalarTraits;
using mod02::Interval;
using mod09::Dual;
using std::size_t;
enum class OpKind { Const, Var, Add, Sub, Mul, Div, Neg, Sin, Cos, Exp };
struct ExprNode;
using Expr = std::shared_ptr<const ExprNode>;
struct ExprNode {
  OpKind kind = OpKind::Const;
  double c = 0;
  Expr a, b;
  static Expr constant(double v) {
    return std::make_shared<ExprNode>(ExprNode{OpKind::Const, v, {}, {}});
  }
  static Expr var() {
    return std::make_shared<ExprNode>(ExprNode{OpKind::Var, 0, {}, {}});
  }
  static Expr unary(OpKind k, Expr x) {
    return std::make_shared<ExprNode>(ExprNode{k, 0, x, {}});
  }
  static Expr binary(OpKind k, Expr x, Expr y) {
    return std::make_shared<ExprNode>(ExprNode{k, 0, x, y});
  }
};
template <class S> S evaluate(const Expr &e, S x, int depth = 0) {
  if (!e || depth > 128)
    throw std::invalid_argument("expression");
  using enum OpKind;
  if (e->kind == Var)
    return x;
  if (e->kind == Const) {
    if (!std::isfinite(e->c))
      throw std::domain_error("constant");
    if constexpr (std::is_same_v<S, Interval>)
      return Interval::from_point_outward(e->c);
    else
      return mod09::make_scalar<S>(e->c);
  }
  auto a = evaluate(e->a, x, depth + 1);
  auto b = [&] { return evaluate(e->b, x, depth + 1); };
  switch (e->kind) {
  case Add:
    return a + b();
  case Sub:
    return a - b();
  case Mul:
    return a * b();
  case Div:
    return a / b();
  case Neg:
    if constexpr (mod09::is_dual_v<S>)
      return S(-a.val, -a.dot);
    else
      return -a;
  default:
    break;
  }
  if constexpr (std::is_same_v<S, Interval>) {
    if (e->kind == Sin)
      return mod02::sin(a);
    if (e->kind == Cos)
      return mod02::sin(a + mod02::kPiInterval * Interval(.5));
    if (e->kind == Exp)
      return mod02::exp(a);
  } else if constexpr (mod09::is_dual_v<S>) {
    if (e->kind == Sin)
      return mod09::d_sin(a);
    if (e->kind == Cos)
      return mod09::d_cos(a);
    if (e->kind == Exp)
      return mod09::d_exp(a);
  } else {
    if (e->kind == Sin)
      return ScalarTraits<S>::sin(a);
    if (e->kind == Cos)
      return ScalarTraits<S>::cos(a);
    if (e->kind == Exp)
      return ScalarTraits<S>::exp(a);
  }
  throw std::invalid_argument("op");
}
template <class S> S eval_scalar(const Expr &e, S x) { return evaluate(e, x); }
template <class S> Dual<S> eval_dual(const Expr &e, Dual<S> x) {
  return evaluate(e, x);
}
inline Interval eval_interval(const Expr &e, Interval x) {
  return evaluate(e, x);
}
struct IdentityCertificate {
  bool verified = false, counterexample_found = false;
  double counterexample_x = 0, max_abs_residual = 0, max_deriv_residual = 0,
         max_interval_width = 0;
  size_t nodes_checked = 0;
  bool samples_agree = false;
};
// Only recognise sin(x)^2 + cos(x)^2 = 1 for a bare variable. Sampling alone
// never proves equality.
inline bool pythagorean(const Expr &l, const Expr &r) {
  using enum OpKind;
  auto square = [](const Expr &t, OpKind op) {
    auto term = [&](const Expr &v) {
      return v && v->kind == op && v->a && v->a->kind == Var;
    };
    return t && t->kind == Mul && term(t->a) && term(t->b);
  };
  return l && r && l->kind == Add && r->kind == Const && r->c == 1 &&
         ((square(l->a, Sin) && square(l->b, Cos)) ||
          (square(l->a, Cos) && square(l->b, Sin)));
}
inline IdentityCertificate certify_identity(const Expr &l, const Expr &r,
                                            double a, double b, size_t n = 24,
                                            double tol = 1e-12) {
  IdentityCertificate t;
  if (!n || !std::isfinite(a) || !std::isfinite(b) || a > b ||
      !std::isfinite(tol) || tol < 0)
    return t;
  auto diff = ExprNode::binary(OpKind::Sub, l, r);
  for (size_t i = 0; i < n; i++) {
    double x = std::lerp(
        a, b, .5 + .5 * std::cos(ScalarTraits<double>::pi() * (i + .5) / n));
    auto y = eval_interval(diff, Interval::from_point_outward(x));
    auto z = eval_dual(diff, Dual<double>(x, 1));
    t.nodes_checked++;
    if (y.is_empty() || !y.is_bounded() || !std::isfinite(z.val) ||
        !std::isfinite(z.dot))
      return t;
    t.max_abs_residual = std::max(t.max_abs_residual, std::abs(z.val));
    t.max_deriv_residual = std::max(t.max_deriv_residual, std::abs(z.dot));
    t.max_interval_width = std::max(t.max_interval_width, y.width());
    if (!y.contains(0.)) {
      t.counterexample_found = true;
      t.counterexample_x = x;
      return t;
    }
  }
  t.samples_agree = t.max_abs_residual <= tol && t.max_deriv_residual <= tol;
  t.verified = t.samples_agree && (pythagorean(l, r) || pythagorean(r, l));
  return t;
}
inline std::string normalize_formula(const std::string &s) {
  std::string out;
  bool gap = false;
  auto word = [](unsigned char c) {
    return std::isalnum(c) || c == '_' || c >= 128;
  };
  for (unsigned char c : s) {
    if (std::isspace(c)) {
      gap = true;
      continue;
    }
    if (gap && !out.empty() && word(out.back()) && word(c))
      out += ' ';
    out += char(c);
    gap = false;
  }
  return out;
}
inline uint64_t fnv1a_64(const std::string &s) {
  uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : s)
    h = (h ^ c) * 1099511628211ULL;
  return h;
}
struct KnowledgeEntry {
  std::string id, algorithm, formula;
  uint64_t fingerprint;
};
class KnowledgeLedger {
  std::vector<KnowledgeEntry> data;
  std::unordered_set<std::string> keys;
  size_t duplicates = 0;

public:
  bool try_insert(const std::string &id, const std::string &name,
                  const std::string &formula) {
    auto a = normalize_formula(name);
    for (auto &c : a)
      c = char(std::tolower((unsigned char)c));
    auto key = std::to_string(a.size()) + ":" + a + normalize_formula(formula);
    if (!keys.insert(key).second) {
      duplicates++;
      return false;
    }
    data.push_back({id, name, formula, fnv1a_64(key)});
    return true;
  }
  size_t size() const { return data.size(); }
  size_t duplicates_rejected() const { return duplicates; }
  const auto &entries() const { return data; }
};
} // namespace mtb::math::mod20
