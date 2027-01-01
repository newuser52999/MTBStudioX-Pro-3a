// H2.1 range regression: reference values generated using 400 decimal digits
// (mpmath 1.3.0), rounded into binary64 double-double components.
#include "mtbx/hi/precise_math.hpp"
#include <cmath>
#include <iostream>
#include <limits>
using namespace mtbx::hi::precise;
namespace {
using Fn = DD(*)(DD) noexcept;
struct Case { Fn f; DD x; DD y; bool exact; };
const Case cases[] = {
    {dd_sqrt, {0x0.0000000000001p-1022, 0x0.0p+0}, {0x1.0000000000000p-537, 0x0.0p+0}, false},
    {dd_log, {0x0.0000000000001p-1022, 0x0.0p+0}, {-0x1.74385446d71c3p+9, -0x1.8e569fa8ee781p-45}, false},
    {dd_sqrt, {0x0.0000000000007p-1022, 0x0.0p+0}, {0x1.52a7fa9d2f8eap-536, -0x1.21c62b033c079p-590}, false},
    {dd_log, {0x0.0000000000007p-1022, 0x0.0p+0}, {-0x1.733f40b165896p+9, -0x1.bf5b81acb73c6p-46}, false},
    {dd_sqrt, {0x1.0000000000000p-1022, 0x0.0p+0}, {0x1.0000000000000p-511, 0x0.0p+0}, false},
    {dd_log, {0x1.0000000000000p-1022, 0x0.0p+0}, {-0x1.6232bdd7abcd2p+9, -0x1.eef3fec1be37fp-46}, false},
    {dd_sqrt, {0x1.56e1fc2f8f359p-997, 0x0.0p+0}, {0x1.a2fe76a3f9475p-499, 0x1.7871024a1f7d2p-556}, false},
    {dd_log, {0x1.56e1fc2f8f359p-997, 0x0.0p+0}, {-0x1.5963447f87fb5p+9, -0x1.aa670d35324e6p-46}, false},
    {dd_sqrt, {0x1.7e43c8800759cp+996, 0x0.0p+0}, {0x1.38d352e5096afp+498, 0x1.ffe14f9c9a5ebp+443}, false},
    {dd_log, {0x1.7e43c8800759cp+996, 0x0.0p+0}, {0x1.5963447f87fb5p+9, 0x1.abccc0710fcd4p-46}, false},
    {dd_sqrt, {0x1.fffffffffffffp+1023, 0x0.0p+0}, {0x1.fffffffffffffp+511, 0x1.0000000000000p+458}, false},
    {dd_log, {0x1.fffffffffffffp+1023, 0x0.0p+0}, {0x1.62e42fefa39efp+9, 0x1.a9c9e3b39803fp-46}, false},
    {dd_log, {0x1.0000000000000p+0, 0x1.0000000000000p-60}, {0x1.0000000000000p-60, -0x1.0000000000000p-121}, false},
    {dd_log, {0x1.0000000000000p+0, -0x1.0000000000000p-60}, {-0x1.0000000000000p-60, -0x1.0000000000000p-121}, false},
    {dd_log, {0x1.0000000000000p+0, 0x1.0000000000000p-200}, {0x1.0000000000000p-200, -0x1.0000000000000p-401}, false},
    {dd_log, {0x1.0000000000000p+0, -0x1.0000000000000p-200}, {-0x1.0000000000000p-200, -0x1.0000000000000p-401}, false},
    {dd_log, {0x1.0000000000000p+0, 0x0.0000000000001p-1022}, {0x0.0000000000001p-1022, -0x0.0p+0}, false},
    {dd_log, {0x1.0000000000000p+0, -0x0.0000000000001p-1022}, {-0x0.0000000000001p-1022, -0x0.0p+0}, false},
    {dd_exp, {-0x1.9000000000000p+9, 0x0.0p+0}, {0x0.0p+0, 0.0}, true},
    {dd_exp, {-0x1.7491eb851eb85p+9, 0x0.0p+0}, {0x0.0p+0, 0.0}, true},
    {dd_exp, {-0x1.7490a3d70a3d7p+9, 0x0.0p+0}, {0x0.0000000000001p-1022, 0.0}, true},
    {dd_exp, {-0x1.7440000000000p+9, 0x0.0p+0}, {0x0.0000000000001p-1022, 0.0}, true},
    {dd_exp, {-0x1.6300000000000p+9, 0x0.0p+0}, {0x0.33802fd28b3c3p-1022, 0.0}, true},
    {dd_exp, {0x1.62e3d70a3d70ap+9, 0x0.0p+0}, {0x1.fe9ce5c4c52b4p+1023, 0x1.a8a120488d827p+969}, false},
    {dd_exp, {0x1.62e3f7ced9168p+9, 0x0.0p+0}, {0x1.ff1fae08204e1p+1023, 0x1.861eb8a56d631p+969}, false},
    {dd_exp, {0x1.62e42fefa39eep+9, 0x0.0p+0}, {0x1.ffffffffffb2ap+1023, 0x1.b0e26345b8dfep+967}, false},
    {dd_exp, {0x1.6300000000000p+9, 0x0.0p+0}, {std::numeric_limits<double>::infinity(), 0.0}, true},
    {dd_exp, {0x1.62e42fefa39efp+9, 0x1.a9c9e3b397f02p-46}, {0x1.fffffffffffffp+1023, -0x1.3d2eeaf40f343p+934}, false},
    {dd_exp, {0x1.62e42fefa39efp+9, 0x1.a9c9e3b39817cp-46}, {std::numeric_limits<double>::infinity(), 0.0}, true},
    {dd_exp, {-0x1.74910d52d3052p+9, 0x1.04e7ce3536161p-46}, {0x0.0p+0, 0.0}, true},
    {dd_exp, {-0x1.74910d52d3052p+9, 0x1.04e7ce35363dbp-46}, {0x0.0000000000001p-1022, 0.0}, true},
};
} // namespace
int main() {
    int checks = 0;
    for (const auto& c : cases) {
        const DD got = c.f(c.x);
        const bool ok = c.exact ? got == c.y :
            (std::isfinite(got.hi) && std::isfinite(got.lo) &&
             dd_rel_err(got, c.y) <= 1e-25);
        if (!ok) { std::cerr << "FAILED case " << checks << '\n'; return 1; }
        ++checks;
    }
    // Confirm unchanged public API behavior for non-finite/domain inputs.
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    if (!std::isnan(dd_sqrt(DD(-1.0)).hi)) return 2;
    ++checks;
    if (!std::isnan(dd_log(DD(0.0)).hi)) return 3;
    ++checks;
    if (!std::isnan(dd_log(DD(nan)).hi)) return 4;
    ++checks;
    if (!std::isinf(dd_sqrt(DD(inf)).hi)) return 5;
    ++checks;
    if (!std::isinf(dd_log(DD(inf)).hi)) return 6;
    ++checks;
    if (dd_exp(DD(-inf)).hi != 0.0) return 7;
    ++checks;
    if (!std::isinf(dd_exp(DD(inf)).hi)) return 8;
    ++checks;
    std::cout << "H2.1 range tests: " << checks << " checks passed\n";
}
