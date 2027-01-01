#include "mtb/mod12_optimal_transport.hpp"
#include "mtb/mod13_bayesian_inference.hpp"
#include "mtb/mod15_spectral_wavelets.hpp"
#include "mtb/mod16_stochastic_sim.hpp"
#include "mtb/mod18_adaptive_precision.hpp"
#include "mtb/mod19_physical_simulation.hpp"
#include "mtb/mod20_ai_math_verification.hpp"
#include <iostream>
using namespace mtb::math;
int count = 0;
void check(bool ok) {
  if (!ok)
    throw std::logic_error("check " + std::to_string(count + 1));
  count++;
}
template <class F> void reject(F f) {
  try {
    f();
  } catch (const std::exception &) {
    check(true);
    return;
  }
  check(false);
}
int main() {
  using V = std::vector<double>;
  V a{.2, .5, .3}, c{0, 1, 4, 1, 0, 1, 4, 1, 0};
  auto r = mod12::sinkhorn_log_domain(a, a, c, .15, 1e-13, 2000);
  check(r.converged && r.marginal_error <= 1e-13);
  reject(
      [&] { (void)mod12::sinkhorn_divergence(a, a, c, c, c, .15, 1e-13, 1); });
  check(mod12::sinkhorn_log_domain<double>({1, 0}, {1}, {0, 1}, .2).converged);
  reject([] { (void)mod12::wasserstein_1d_exact<double>({}, {}, {}, {}); });
  check(std::abs(mod12::bures_wasserstein_2d_gaussian<double>(0, 0, 0, 0, 0, 0,
                                                              0, 1, 0, 1) -
                 std::sqrt(2.)) < 1e-14);
  check(!std::isfinite(mod13::split_rhat({V(8, 1), V(8, 2)})));
  check(mod13::estimate_ess(V(15, 2)) == 0);
  reject([] {
    std::vector<mod15::Complex<double>> a(3);
    mod15::fft_radix2(a);
  });
  reject([] { (void)mod15::dwt_haar_forward(V(3)); });
  reject([] { (void)mod15::dwt_db4_forward(V(5)); });
  reject([] { (void)mod16::radical_inverse(7, 1); });
  reject([] {
    mod16::Sobol2D s;
    s.n = UINT32_MAX;
    (void)s.next();
  });
  reject([] { (void)mod18::mixed_precision_iterative_refinement({}, {}, 5); });
  mod19::XpbdParticle p{{0, 0, 0}, 0}, q{{2, 0, 0}, 0};
  double lambda = 0;
  check(mod19::xpbd_solve_distance(p, q, 1, 0, .01, lambda) == 1);
  reject([&] { (void)mod19::xpbd_solve_distance(p, q, 1, 0, 0, lambda); });
  using namespace mod20;
  auto x = ExprNode::var();
  check(!certify_identity(x, x, -1, 1, 0).verified);
  auto s = certify_identity(x, x, -1, 1);
  check(s.samples_agree && !s.verified);
  auto nan = ExprNode::binary(OpKind::Div, x, ExprNode::constant(0));
  check(!certify_identity(nan, nan, -1, 1).samples_agree);
  KnowledgeLedger ledger;
  for (auto f : {"a+b", "A+b", "a-b", "a b", "ab"})
    check(ledger.try_insert(f, "test", f));
  std::cout << count << " edge checks passed\n";
}
