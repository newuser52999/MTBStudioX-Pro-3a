// Generated with mpmath at 90 digits. H2.3 near-zero exp/log and safe lengths.
#include "mtbx/hi/precise_math.hpp"
#include <cmath>
#include <iostream>
using namespace mtbx::hi::precise;
static int checks = 0, failed = 0;
static void near(DD got, DD want, double tol, const char* what) { ++checks; const double e = dd_rel_err(got, want); if (!(e <= tol)) { ++failed; std::cerr << "FAILED " << what << " rel err " << e << "\n"; } }
int main() {
    near(dd_expm1(DD(0x1p-70)), DD(0x1.0000000000000p-70, 0x1.0000000000000p-141), 1e-30, "expm1(0x1p-70)");
    near(dd_expm1(DD(-0x1p-70)), DD(-0x1.0000000000000p-70, 0x1.0000000000000p-141), 1e-30, "expm1(-0x1p-70)");
    near(dd_expm1(DD(0x1.5p-30)), DD(0x1.5000000372000p-30, 0x1.81e00001fa760p-92), 1e-30, "expm1(0x1.5p-30)");
    near(dd_expm1(DD(-0x1.8p-12)), DD(-0x1.7fee008ffca01p-12, -0x1.97933a247d754p-71), 1e-30, "expm1(-0x1.8p-12)");
    near(dd_expm1(DD(0x1p-2)), DD(0x1.22d78f0fa061ap-2, -0x1.89843c4964554p-56), 1e-30, "expm1(0x1p-2)");
    near(dd_expm1(DD(-0x1.ffp-3)), DD(-0x1.c43cac616d5b6p-3, -0x1.248e5acfd62aap-57), 1e-30, "expm1(-0x1.ffp-3)");
    near(dd_expm1(DD(0x1.6p+1)), DD(0x1.d49070bdbe8fdp+3, 0x1.67751198a5b27p-52), 1e-30, "expm1(0x1.6p+1)");
    near(dd_expm1(DD(-0x1.4p+3)), DD(-0x1.fffa0ca192a6ep-1, -0x1.b2b1d26dc557bp-58), 1e-30, "expm1(-0x1.4p+3)");
    near(dd_log1p(DD(0x1p-70)), DD(0x1.0000000000000p-70, -0x1.0000000000000p-141), 1e-30, "log1p(0x1p-70)");
    near(dd_log1p(DD(-0x1p-70)), DD(-0x1.0000000000000p-70, -0x1.0000000000000p-141), 1e-30, "log1p(-0x1p-70)");
    near(dd_log1p(DD(0x1.3p-30)), DD(0x1.2ffffffd2e000p-30, 0x1.1dcaaaa6b088bp-91), 1e-30, "log1p(0x1.3p-30)");
    near(dd_log1p(DD(-0x1.8p-12)), DD(-0x1.8012012014418p-12, -0x1.3acbcf76e0326p-66), 1e-30, "log1p(-0x1.8p-12)");
    near(dd_log1p(DD(0x1p-3)), DD(0x1.e27076e2af2e6p-4, -0x1.61578001e0162p-60), 1e-30, "log1p(0x1p-3)");
    near(dd_log1p(DD(-0x1.ffp-3)), DD(-0x1.25eb849ff2443p-2, -0x1.281fbb5c6c88dp-59), 1e-30, "log1p(-0x1.ffp-3)");
    near(dd_log1p(DD(0x1.8p+0)), DD(0x1.d5240f0e0e078p-1, -0x1.7df5360740fe5p-55), 1e-30, "log1p(0x1.8p+0)");
    near(dd_log1p(DD(0x1p+20)), DD(0x1.bb9d3deb8c76bp+3, 0x1.711b1f1d35a78p-56), 1e-30, "log1p(0x1p+20)");
    near(dd_hypot(DD(0x1p+1000), DD(0x1p+1000)), DD(0x1.6a09e667f3bcdp+1000, -0x1.bdd3413b26456p+946), 1e-30, "hypot(0x1p+1000,0x1p+1000)");
    near(dd_hypot(DD(0x1p-1060), DD(0x1p-1065)), DD(0x0.0000000004008p-1022, -0x0.0p+0), 1e-30, "hypot(0x1p-1060,0x1p-1065)");
    near(dd_hypot(DD(0x1.8p+0), DD(0x1p+1)), DD(0x1.4000000000000p+1, 0x0.0p+0), 1e-30, "hypot(0x1.8p+0,0x1p+1)");
    near(dd_hypot(DD(0x1p+600), DD(0x1p-600)), DD(0x1.0000000000000p+600, 0x0.0p+0), 1e-30, "hypot(0x1p+600,0x1p-600)");
    { const double v[] = {0x1p+1020, -0x1.8p+1019, 0x1p+1018}; near(dd_norm2(v), DD(0x1.465655f122ff6p+1020, 0x1.862c5d2f0ca4cp+966), 1e-30, "norm2 huge"); }
    { const double v[] = {0x1p-1070, 0x1p-1072, -0x1p-1071}; ++checks; if (!(dd_norm2(v).hi > 0.0 && std::fabs(dd_norm2(v).hi - 9e-323) <= 0x1p-1074)) { ++failed; std::cerr << "FAILED norm2 subnormal\n"; } }
    // log1p of a DD input whose low limb is lost when forming 1 + x.
    near(dd_log1p(DD(0x1p-60, 0x1p-118)), DD(0x1.0000000000000p-60, 0x1.c000000000000p-119), 1e-30, "log1p(2^-60 + 2^-118)");
    ++checks; if (!(dd_rel_err(dd_log(DD(1.0) + DD(0x1p-60, 0x1p-118)), DD(0x1.0000000000000p-60, 0x1.c000000000000p-119)) > 1e-25)) { ++failed; std::cerr << "FAILED: expected log(1+x) to miss the target\n"; }
    // Why these exist: the plain formulas fail where these succeed.
    ++checks; if (!(dd_rel_err(dd_exp(DD(0x1p-70)) - DD(1.0), dd_expm1(DD(0x1p-70))) > 1e-25)) { ++failed; std::cerr << "FAILED: expected exp(x)-1 to miss the 1e-25 target at x=2^-70\n"; }
    ++checks; if (!std::isinf(std::sqrt(0x1p+1000 * 0x1p+1000)) || std::isinf(dd_hypot(DD(0x1p+1000), DD(0x1p+1000)).hi)) { ++failed; std::cerr << "FAILED: overflow demonstration\n"; }
    // Special values follow the library's conventions.
    ++checks; if (!std::isnan(dd_log1p(DD(-1.0)).hi) || !std::isnan(dd_log1p(DD(-2.0)).hi)) { ++failed; std::cerr << "FAILED log1p domain\n"; }
    ++checks; if (dd_expm1(DD(0.0)).hi != 0.0 || dd_log1p(DD(0.0)).hi != 0.0 || dd_hypot(DD(0.0), DD(0.0)).hi != 0.0) { ++failed; std::cerr << "FAILED zeros\n"; }
    ++checks; if (!std::isinf(dd_hypot(DD(HUGE_VAL), DD(std::nan(""))).hi) || !std::isnan(dd_hypot(DD(1.0), DD(std::nan(""))).hi)) { ++failed; std::cerr << "FAILED hypot inf/nan\n"; }
    ++checks; if (!(std::fabs(dd_expm1(DD(-800.0)).hi + 1.0) == 0.0)) { ++failed; std::cerr << "FAILED expm1(-800)\n"; }
    if (failed) { std::cerr << failed << " of " << checks << " H2.3 checks failed\n"; return 1; }
    std::cout << "H2.3 expm1/log1p/hypot/norm2 tests: " << checks << " checks passed\n";
    return 0;
}
