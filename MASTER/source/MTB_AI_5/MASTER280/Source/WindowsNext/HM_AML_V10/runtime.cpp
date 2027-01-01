#include "runtime.hpp"
#include "mtb/mod01_high_precision.hpp"
#include "mtb/mod02_interval.hpp"
#include "mtb/mod03_remez_chebyshev.hpp"
#include "mtb/mod04_sparse_solvers.hpp"
#include "mtb/mod05_multigrid_adaptive.hpp"
#include "mtb/mod06_constrained_opt.hpp"
#include "mtb/mod07_lie_groups.hpp"
#include "mtb/mod08_differential_geometry.hpp"
#include "mtb/mod09_autodiff.hpp"
#include "mtb/mod10_variational_calculus.hpp"
#include "mtb/mod11_pde_solvers.hpp"
#include "mtb/mod12_optimal_transport.hpp"
#include "mtb/mod13_bayesian_inference.hpp"
#include "mtb/mod14_tensor_decomposition.hpp"
#include "mtb/mod15_spectral_wavelets.hpp"
#include "mtb/mod16_stochastic_sim.hpp"
#include "mtb/mod17_numerical_stability.hpp"
#include "mtb/mod18_adaptive_precision.hpp"
#include "mtb/mod19_physical_simulation.hpp"
#include "mtb/mod20_ai_math_verification.hpp"
#include <iomanip>
#include <locale>
#include <sstream>
#include <span>
namespace mtb::math10 {
using namespace mtb::math;
const std::vector<Lesson> &lessons() {
  static const std::vector<Lesson> entries = {
#include "lessons.inc"
  };
  return entries;
}
const char *usage(unsigned id) {
  static constexpr const char *menu[] = {
      "Local maths. Use /math ID numbers, or /math ID for help.",
      "Exact expansion sum: values...",
      "Square interval: lower upper",
      "Chebyshev series: x in [-1,1] then coefficients c0 c1 ...",
      "Poisson PCG: square grid forcing values, 2..16 per side",
      "Integrate exp(-x*x): lower upper in [-8,8]",
      "Fit constant by least squares (trust region): observations...",
      "Quaternion SLERP: t then two unit quaternions in w x y z order",
      "Unit sphere arc in radians: two unit xyz vectors",
      "Value and derivative of sin: radians",
      "Unit harmonic Verlet: position momentum seconds (one step)",
      "Heat diffusion on unit interval: diffusivity then zero-ended profile, "
      "one 120 Hz step",
      "Wasserstein-2: equal-size sample sets concatenated",
      "Gaussian posterior mean and variance: priorMean priorVariance "
      "noiseVariance observations...",
      "Singular values: 2x2 matrix row major",
      "FFT real input: power-of-two samples, returns real/imaginary pairs",
      "Inverse standard normal CDF: probability",
      "Estimated 1-norm condition: 2x2 matrix row major",
      "Adaptive Horner: x then ascending polynomial coefficients",
      "Neo-Hookean energy: mu lambda F00 F01 F10 F11",
      "Expression value and derivative: radians for sin(x)^2+cos(x)^2"};
  return id <= 20 ? menu[id] : "Unknown module";
}
static void require(bool condition) {
  if (!condition)
    throw std::invalid_argument("Invalid input or numerical failure");
}
static bool unit(const Values &a, size_t start, size_t n) {
  double norm = 0;
  for (size_t i = 0; i < n; i++)
    norm += a[start + i] * a[start + i];
  return std::abs(norm - 1) < 1e-8;
}
static void require_input(double x) {
  require(std::isfinite(x) && std::abs(x) <= 1e100);
}
// Module 14 has exactly four inputs and two outputs. Keep both extents
// visible until the final conversion to the existing owning Result.
// Keep the matrix workspace out of unrelated module calls.
#if defined(_MSC_VER)
__declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static Result checked_pair(const Values &args) {
  require(args.size() == 4);
  const std::array<double, 4> a{args[0], args[1], args[2], args[3]};
  for (double x : a)
    require_input(x);
  const auto s = mod14::singular_pair(a[0], a[1], a[2], a[3]);
  require(std::isfinite(s[0]) && std::isfinite(s[1]));
  return {true, {s[0], s[1]}, {}};
}
// Three nodes and one timestep: use the shared PDE update without
// constructing the intermediate solver result or copying the input slice.
#if defined(_MSC_VER)
__declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static Result checked_heat_three_nodes(const Values &a) {
  for (double x : a)
    require_input(x);
  const double nu = a[0];
  require(nu >= 0 && nu <= 1e6 && a[1] == 0 && a[3] == 0);
  const double dx = 1. / 2.;
  const double r = nu * (1. / 120) / (dx * dx);
  const double middle = mod11::heat_single_interior_step(
      a[1], a[2], a[3], r * .5, 1. - r, 1. + r);
  require(std::isfinite(middle));
  return {true, {0., middle, 0.}, {}};
}
// Keep observation work out of the common dispatcher.
#if defined(_MSC_VER)
__declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static Result checked_gaussian(const Values &args) {
  require(args.size() >= 4 && args.size() <= 256);
  require(args[1] >= 1e-100 && args[2] >= 1e-100);
  // Ordered comparison rejects NaNs and infinities as well as outliers.
  // Reduce without a per-element exception branch.
  unsigned invalid = 0;
  for (double x : args) invalid |= !(std::abs(x) <= 1e100);
  require(invalid == 0);
  const auto r = mod13::conjugate_gaussian_1d_view(
      args[0], args[1], args[2], std::span<const double>(args).subspan(3));
  require(std::isfinite(r.mean) && std::isfinite(r.variance));
  return {true, {r.mean, r.variance}, {}};
}
// Isolate the quaternion working set from all other module calls.
#if defined(_MSC_VER)
__declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static Result checked_rotation(const Values &args) {
  // A fixed pair of unit quaternions. Validate before squaring and
  // return the existing SLERP kernel's four components directly.
  require(args.size() == 9);
  const double t = args[0];
  require(t >= 0. && t <= 1.);
  for (size_t i = 1; i < 9; ++i) require_input(args[i]);
  require(unit(args, 1, 4) && unit(args, 5, 4));
  const auto q = mod07::quat_slerp<double>(
      {args[1], args[2], args[3], args[4]},
      {args[5], args[6], args[7], args[8]}, t);
  require(std::isfinite(q.w) && std::isfinite(q.x) &&
          std::isfinite(q.y) && std::isfinite(q.z));
  return {true, {q.w, q.x, q.y, q.z}, {}};
}
// The shared PCG solver uses a 1e-30 norm floor. Normalize tiny,
// nonzero right-hand sides by an exact power of two so this floor
// does not turn a nonzero forcing into an accepted zero solution.
#if defined(_MSC_VER)
__declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static Values scaled_poisson(const mod04::CsrMatrix& A, const Values& a,
                             Values y, double magnitude) {
  int exponent = 0;
  std::frexp(magnitude, &exponent);
  const auto n = a.size();
  Values rhs(n);
  for (size_t i = 0; i < n; ++i) rhs[i] = std::scalbn(a[i], -exponent);
  auto r = mod04::solve_pcg(A, rhs, y, mod04::PreconditionerKind::Ic0,
                            1e-10, 1000);
  require(r.converged && r.true_rel_residual <= 1e-10);
  // Recheck the representable output, not just the normalized solve.
  // Subnormal rounding can make the requested residual unattainable.
  Values restored(n), residual(n);
  for (size_t i = 0; i < n; ++i) {
    y[i] = std::scalbn(y[i], exponent);
    restored[i] = std::scalbn(y[i], -exponent);
  }
  A.spmv(restored, residual);
  for (size_t i = 0; i < n; ++i) residual[i] -= rhs[i];
  require(mod04::norm2(residual) <= 1e-10 * mod04::norm2(rhs));
  return y;
}
static Values solve(unsigned id, const Values &a) {
  const size_t n = a.size();
  require(n && n <= 256);
  for (double x : a)
    require_input(x);
  const double x = a[0];
  switch (id) {
  case 1:
    return {mod01::exact_sum(a)};
  case 4: {
    size_t side = size_t(std::sqrt(double(n)));
    require(side >= 2 && side * side == n);
    auto A = mod04::build_poisson_2d_csr(side, side, 1.0);
    Values y(n);
    // Usually the first non-tiny input is enough to retain the original
    // path. Only scan for an exponent if every input is tiny.
    if (std::none_of(a.begin(), a.end(), [](double v) {
          return std::abs(v) >= 1e-30;
        })) {
      double magnitude = 0.0;
      for (double v : a) magnitude = (std::max)(magnitude, std::abs(v));
      if (magnitude > 0.0) return scaled_poisson(A, a, std::move(y), magnitude);
    }
    auto r =
        mod04::solve_pcg(A, a, y, mod04::PreconditionerKind::Ic0, 1e-10, 1000);
    require(r.converged && r.true_rel_residual <= 1e-10);
    return y;
  }
  case 5: {
    require(n == 2 && x <= a[1] && x >= -8 && a[1] <= 8);
    auto r = mod05::integrate_gk15([](double u) { return std::exp(-u * u); }, x,
                                   a[1]);
    require(r.converged);
    return {r.value};
  }
  case 6:
    // This runtime command is the unconstrained, scalar constant fit.
    // Its unique minimizer is the observation mean (Hessian n>0).
    // The general trust-region solver in Module 6 remains available
    // for nonlinear/constrained problems. Reuse the shared adaptive
    // observation reducer (Module 13's Module 1 compensated lanes and
    // exact expansion fallback); bounded inputs cannot overflow.
    return {mod13::observation_sum(a) / static_cast<double>(n)};
  case 8:
    require(n == 6 && unit(a, 0, 3) && unit(a, 3, 3));
    return {mod08::sphere_geodesic_distance<double>({x, a[1], a[2]},
                                                    {a[3], a[4], a[5]})};
  case 10: {
    require(n == 3 && std::abs(a[2]) <= 1);
    mod10::FixedPhaseState<double,1> s{{x}, {a[1]}};
    mod10::step_verlet(s, [](const std::array<double,1> &q) {
      return std::array<double,1>{-q[0]};
    }, a[2]);
    return {s.q[0], s.p[0]};
  }
  case 11:
    require(n >= 4 && x >= 0 && x <= 1e6 && a[1] == 0 && a.back() == 0);
    return mod11::solve_heat_1d_crank_nicolson<double>(
               Values(a.begin() + 1, a.end()), 1., x, 1. / 120, 1)
        .u;
  case 12: {
    require(n % 2 == 0);
    Values w(n / 2, 2. / n);
    const std::span<const double> positions(a);
    return {mod12::wasserstein_1d_exact_view<double>(
        positions.first(n / 2), w, positions.subspan(n / 2), w, 2)};
  }
  case 15: {
    std::vector<mod15::Complex<double>> v;
    v.reserve(n);
    for (double z : a)
      v.emplace_back(z);
    mod15::fft_radix2(v);
    Values out;
    out.reserve(2 * n);
    for (auto z : v) {
      out.push_back(z.re);
      out.push_back(z.im);
    }
    return out;
  }
  case 16:
    require(n == 1);
    return {mod16::norm_inv_cdf(x)};
  case 17: {
    require(n == 4);
    auto c = mod17::estimate_cond1(a, 2);
    require(c < 1e300);
    return {c};
  }
  case 18: {
    require(n >= 2 && std::abs(x) <= 2);
    return {mod18::adaptive_horner_view(std::span(a).subspan(1), x)
                .value.to_double()};
  }
  case 19:
    require(n == 6 && x > 0 && a[1] >= 0);
    return {mod19::neo_hookean_2d_energy<double>({a[2], a[3], a[4], a[5]}, x,
                                                 a[1])};
  case 20: {
    require(n == 1);
    using E = mod20::ExprNode;
    using O = mod20::OpKind;
    // This runtime command always evaluates the same immutable graph.
    // Construct it once; the generic dual evaluator remains unchanged.
    static const auto expr = [] {
      auto v = E::var(), s = E::unary(O::Sin, v), c = E::unary(O::Cos, v);
      return E::binary(O::Add, E::binary(O::Mul, s, s), E::binary(O::Mul, c, c));
    }();
    auto d = mod20::eval_dual(expr, mod09::Dual<double>(x, 1));
    return {d.val, d.dot};
  }
  default:
    throw std::invalid_argument("Module must be 1 through 20");
  }
}
Result run(unsigned id, const Values &args) {
  try {
    switch (id) {
    case 14:
      return checked_pair(args);
    case 11:
      if (args.size() == 4) return checked_heat_three_nodes(args);
      break;
    // Fixed input and output counts, with the existing outward-rounded kernel.
    case 2: {
      require(args.size() == 2);
      const double lo = args[0], hi = args[1];
      require_input(lo);
      require_input(hi);
      require(lo <= hi);
      const auto s = mod02::sqr({lo, hi});
      require(std::isfinite(s.lo) && std::isfinite(s.hi));
      return {true, {s.lo, s.hi}, {}};
    }
    case 3: {
      require(args.size() >= 2 && args.size() <= 256);
      const double x = args.front();
      require(std::abs(x) <= 1.);
      const auto coefficients = std::span<const double>(args).subspan(1);
      for (double c : coefficients) require_input(c);
      const double v = mod03::eval_chebyshev_clenshaw_view<double>(coefficients, x);
      require(std::isfinite(v));
      return {true, {v}, {}};
    }
    case 7:
      return checked_rotation(args);
    case 9: {
      require(args.size() == 1);
      require_input(args.front());
      const auto y = mod09::d_sin(mod09::Dual<double>(args.front(), 1));
      require(std::isfinite(y.val) && std::isfinite(y.dot));
      return {true, {y.val, y.dot}, {}};
    }
    case 13:
      return checked_gaussian(args);
    default:
      break;
    }
    auto v = solve(id, args);
    for (double x : v)
      require(std::isfinite(x));
    return {true, std::move(v), {}};
  } catch (const std::exception &e) {
    return {false, {}, e.what()};
  }
}
std::string command(const std::string &prompt) {
  std::istringstream in(prompt);
  in.imbue(std::locale::classic());
  std::string prefix;
  in >> prefix;
  if (prefix != "/math")
    return {};
  std::ostringstream out;
  out.imbue(std::locale::classic());
  in >> std::ws;
  if (in.eof()) {
    out << usage(0);
    for (unsigned i = 1; i <= 20; i++)
      out << "\n" << i << " " << usage(i);
    return out.str();
  }
  int id = 0;
  if (!(in >> id) || id < 1 || id > 20)
    return "Error: expected module 1 to 20";
  Values a;
  while (!(in >> std::ws).eof()) {
    double v;
    if (a.size() >= 256 || !(in >> v))
      return "Error: expected up to 256 numbers";
    a.push_back(v);
  }
  if (a.empty()) {
    out << usage(id);
    for (auto &l : lessons())
      if (l.module == unsigned(id))
        out << "\n" << l.title << "\n" << l.summary << "\n" << l.source;
    return out.str();
  }
  auto r = run(id, a);
  if (!r.ok)
    return "Error: " + r.error + "\n" + usage(id);
  out << "HM AML V10 / " << id << " = " << std::setprecision(17);
  for (auto v : r.values)
    out << v << " ";
  return out.str();
}
bool blend(std::array<double, 4> &q, const std::array<double, 4> &target,
           double t) {
  Values v{t};
  for (auto r : {q, target}) {
    double n = std::hypot(std::hypot(r[0], r[1]), std::hypot(r[2], r[3]));
    if (!std::isfinite(n) || n < 1e-12)
      return false;
    for (double x : r)
      v.push_back(x / n);
  }
  auto y = run(7, v);
  if (!y.ok)
    return false;
  std::copy(y.values.begin(), y.values.end(), q.begin());
  return true;
}
bool tether(double &x, double &y, double ax, double ay, double length, double w,
            double compliance, double &lambda) {
  for (double v : {x, y, ax, ay, length, w, compliance, lambda})
    if (!std::isfinite(v))
      return false;
  if (length < 0 || w <= 0 || compliance < 0)
    return false;
  mod19::XpbdParticle p{{x, y, 0}, w}, anchor{{ax, ay, 0}, 0};
  double l = lambda;
  auto err =
      mod19::xpbd_solve_distance(p, anchor, length, compliance, 1. / 120, l);
  if (!std::isfinite(err) || err > 1e-8 * (1 + length) || !std::isfinite(l))
    return false;
  x = p.x[0];
  y = p.x[1];
  lambda = l;
  return true;
}
// Exact integer-factor reductions for straight-alpha sRGB preview images.
// Accumulate in linear light with error-free TwoSum residuals.
bool area(const std::vector<unsigned char> &src, unsigned w, unsigned h,
          unsigned dw, unsigned dh, std::vector<unsigned char> &dst) {
  if (!dw || !dh || w > 16384 || h > 16384 || w < dw || h < dh || w % dw ||
      h % dh || src.size() != size_t(w) * h * 4)
    return false;
  static const auto linear = []() {
    std::array<double, 256> v{};
    for (size_t i = 0; i < v.size(); ++i) {
      double x = i / 255.;
      v[i] = x <= .04045 ? x / 12.92 : std::pow((x + .055) / 1.055, 2.4);
    }
    return v;
  }();
  const auto sx = w / dw, sy = h / dh;
  std::vector<unsigned char> out(size_t(dw) * dh * 4);
  for (unsigned y = 0; y < dh; y++)
    for (unsigned x = 0; x < dw; x++) {
      double a = 0, sum[3]{}, error[3]{};
      for (unsigned j = y * sy; j < (y + 1) * sy; j++)
        for (unsigned i = x * sx; i < (x + 1) * sx; i++) {
          const auto p = &src[(size_t(j) * w + i) * 4];
          a += p[3];
          for (int c = 0; c < 3; c++) {
            auto s = mod01::two_sum(sum[c], linear[p[c]] * p[3]);
            sum[c] = s.s;
            error[c] += s.e;
          }
        }
      auto q = &out[(size_t(y) * dw + x) * 4];
      q[3] = static_cast<unsigned char>(std::lround(a / (sx * sy)));
      if (a > 0)
        for (int c = 0; c < 3; c++) {
          double v = std::clamp((sum[c] + error[c]) / a, 0., 1.);
          q[c] = static_cast<unsigned char>(std::lround(
              255 * (v <= .0031308 ? 12.92 * v
                                   : 1.055 * std::pow(v, 1 / 2.4) - .055)));
        }
    }
  dst.swap(out);
  return true;
}
} // namespace mtb::math10
