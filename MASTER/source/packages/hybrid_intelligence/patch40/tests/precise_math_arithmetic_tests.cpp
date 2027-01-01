// H2.2 fixed vectors, independently generated with mpmath 400 decimal
// digits and exact rational decimal rounding. No Python dependency at runtime.
#include "mtbx/hi/precise_math.hpp"
#include <cmath>
#include <limits>
#include <iostream>
using namespace mtbx::hi::precise;
int main() {
    int checks=0;
    auto check=[&](bool ok) { ++checks; if (!ok) std::cerr << "H2.2 FAILED check " << checks << '\n'; return ok; };
    auto near=[](DD got, DD want, bool exact) {
        return exact ? got==want : std::isfinite(got.hi) && std::isfinite(got.lo) &&
          dd_rel_err(got,want)<=1e-25;
    };
    bool ok=true;
    ok = check(near(DD{0x0.0000000000001p-1022, 0x0.0p+0}/DD{0x0.0000000000007p-1022, 0x0.0p+0}, DD{0x1.2492492492492p-3, 0x1.2492492492492p-57}, false)) && ok;
    ok = check(near(DD{0x1.fffffffffffffp+1023, 0x0.0p+0}/DD{0x1.fffffffffffffp+1023, 0x0.0p+0}, DD{0x1.0000000000000p+0, 0x0.0p+0}, false)) && ok;
    ok = check(near(DD{0x1.fffffffffffffp+1023, 0x0.0p+0}/DD{0x0.0000000000001p-1022, 0x0.0p+0}, DD(std::numeric_limits<double>::infinity()), true)) && ok;
    ok = check(near(DD{0x0.0000000000001p-1022, 0x0.0p+0}/DD{0x1.fffffffffffffp+1023, 0x0.0p+0}, DD(0x0.0p+0), true)) && ok;
    ok = check(near(DD{-0x0.0000000000001p-1022, 0x0.0p+0}/DD{0x0.0000000000007p-1022, 0x0.0p+0}, DD{-0x1.2492492492492p-3, -0x1.2492492492492p-57}, false)) && ok;
    ok = check(near(DD{0x1.0000000000000p+0, 0x0.0p+0}/DD{0x1.8000000000000p+1, 0x0.0p+0}, DD{0x1.5555555555555p-2, 0x1.5555555555555p-56}, false)) && ok;
    ok = check(near(DD{0x1.56e1fc2f8f359p-997, 0x0.0p+0}/DD{0x1.d0b15a491eb84p-931, 0x0.0p+0}, DD{0x1.79ca10c924224p-67, -0x1.7c0d6dc26f5a1p-122}, false)) && ok;
    ok = check(near(DD{0x1.7e43c8800759cp+996, 0x0.0p+0}/DD{0x1.7e43c8800759cp+996, 0x0.0p+0}, DD{0x1.0000000000000p+0, 0x0.0p+0}, false)) && ok;
    ok = check(near(DD{0x0.0000000000003p-1022, 0x0.0p+0}/DD{0x1.0000000000000p+1, 0x0.0p+0}, DD(0x0.0000000000002p-1022), true)) && ok;
    ok = check(near(DD{0x0.0000000000001p-1022, 0x0.0p+0}/DD{0x1.0000000000000p+1, 0x0.0p+0}, DD(0x0.0p+0), true)) && ok;
    ok = check(near(DD{0x1.7e43c8800759cp+996, 0x0.0p+0}/DD{0x1.8000000000000p+1, 0x0.0p+0}, DD{0x1.fdafb60009cd0p+994, 0x0.0p+0}, false)) && ok;
    ok = check(near(DD{0x1.0000000000000p+0, -0x1.0000000000000p-54}/DD{0x1.0000000000000p+0, 0x1.0000000000000p-54}, DD{0x1.fffffffffffffp-1, 0x1.0000000000000p-107}, false)) && ok;
    ok = check(near(dd_pow(DD{0x1.0000000000000p+1, 0x0.0p+0}, -1075LL), DD(0x0.0p+0), true)) && ok;
    ok = check(near(dd_pow(DD{0x1.0000000000000p+1, 0x0.0p+0}, -1074LL), DD(0x0.0000000000001p-1022), true)) && ok;
    ok = check(near(dd_pow(DD{0x1.0000000000000p+1, 0x0.0p+0}, 1024LL), DD(std::numeric_limits<double>::infinity()), true)) && ok;
    ok = check(near(dd_pow(DD{0x1.0000000000000p-1, 0x0.0p+0}, -1023LL), DD{0x1.0000000000000p+1023, 0x0.0p+0}, false)) && ok;
    ok = check(near(dd_pow(DD{-0x1.0000000000000p+1, 0x0.0p+0}, -3LL), DD{-0x1.0000000000000p-3, 0x0.0p+0}, false)) && ok;
    ok = check(near(dd_pow(DD{-0x1.0000000000000p+1, 0x0.0p+0}, 1025LL), DD(-std::numeric_limits<double>::infinity()), true)) && ok;
    ok = check(near(dd_pow(DD{0x1.fffffffffffffp+1023, 0x0.0p+0}, 1LL), DD{0x1.fffffffffffffp+1023, 0x0.0p+0}, false)) && ok;
    ok = check(near(dd_pow(DD{0x0.0000000000001p-1022, 0x0.0p+0}, 1LL), DD(0x0.0000000000001p-1022), true)) && ok;
    ok = check(near(dd_pow(DD{0x1.38d352e5096afp+498, 0x0.0p+0}, -2LL), DD{0x1.56e1fc2f8f359p-997, 0x0.000000028fb7cp-1022}, false)) && ok;
    ok = check(near(dd_pow(DD{0x1.a2fe76a3f9475p-499, 0x0.0p+0}, -2LL), DD{0x1.7e43c8800759cp+996, -0x1.c043d91df9cf9p+942}, false)) && ok;
    ok = check(near(dd_pow(DD{-0x1.0000000000000p+0, 0x0.0p+0}, std::numeric_limits<long long>::min()), DD{0x1.0000000000000p+0, 0x0.0p+0}, false)) && ok;
    ok = check(near(dd_pow(DD{0x1.0000000000000p+0, 0x1.0000000000000p-60}, 9223372036854775807LL), DD{0x1.749ea7d470c6ep+11, -0x1.6891866a18bcdp-45}, false)) && ok;
    ok = check(near(dd_pow(DD{0x1.0000000000000p+0, -0x1.0000000000000p-60}, std::numeric_limits<long long>::min()), DD{0x1.749ea7d470c6ep+11, -0x1.2df090053299dp-46}, false)) && ok;
    ok = check(near(dd_pow(DD{0x1.0000000000000p+0, 0x1.0000000000000p-54}, 10000LL), DD{0x1.00000000009c4p+0, 0x1.7d6e7c00004d9p-83}, false)) && ok;
    ok = check(near(dd_pow(DD{0x1.4000000000000p+0, 0x0.0p+0}, 8LL), DD{0x1.7d78400000000p+2, 0x0.0p+0}, false)) && ok;
    ok = check(near(dd_pow(DD{0x1.0000000000000p+1, 0x0.0p+0}, DD{0x1.0000000000000p-1, 0x0.0p+0}), DD{0x1.6a09e667f3bcdp+0, -0x1.bdd3413b26456p-54}, false)) && ok;
    ok = check(near(dd_pow(DD{0x1.9000000000000p+6, 0x0.0p+0}, DD{-0x1.0000000000000p-1, 0x0.0p+0}), DD{0x1.999999999999ap-4, -0x1.999999999999ap-58}, false)) && ok;
    ok = check(near(dd_pow(DD{0x1.0000000000000p+1, 0x0.0p+0}, DD{0x1.fffffffffffffp+1023, 0x0.0p+0}), DD(std::numeric_limits<double>::infinity()), true)) && ok;
    ok = check(near(dd_pow(DD{0x1.0000000000000p+1, 0x0.0p+0}, DD{-0x1.fffffffffffffp+1023, 0x0.0p+0}), DD(0x0.0p+0), true)) && ok;
    ok = check(near(dd_pow(DD{0x1.0000000000000p+0, 0x0.0000000000001p-1022}, DD{0x1.fffffffffffffp+1023, 0x0.0p+0}), DD{0x1.0000000000004p+0, 0x1.8000000000001p-102}, false)) && ok;
    ok = check(near(dd_pow(DD{0x0.0000000000001p-1022, 0x0.0p+0}, DD{0x1.0000000000000p-1, 0x0.0p+0}), DD{0x1.0000000000000p-537, 0x0.0p+0}, false)) && ok;
    ok = check(near(dd_pow(DD{0x1.7e43c8800759cp+996, 0x0.0p+0}, DD{-0x1.0000000000000p-1, 0x0.0p+0}), DD{0x1.a2fe76a3f9475p-499, -0x1.eb55f4c84220cp-554}, false)) && ok;
    ok = check(dd_to_string(DD{0x0.0000000000001p-1022, 0x0.0p+0}, 1) == "5e-324") && ok;
    ok = check(dd_to_string(DD{0x0.0000000000001p-1022, 0x0.0p+0}, 34) == "4.940656458412465441765687928682214e-324") && ok;
    ok = check(dd_to_string(DD{0x1.fffffffffffffp+1023, 0x0.0p+0}, 34) == "1.797693134862315708145274237317044e+308") && ok;
    ok = check(dd_to_string(DD{-0x1.fffffffffffffp+1023, 0x0.0p+0}, 32) == "-1.7976931348623157081452742373170e+308") && ok;
    ok = check(dd_to_string(DD{0x1.56e1fc2f8f359p-997, 0x0.0p+0}, 32) == "1.0000000000000000250590918352088e-300") && ok;
    ok = check(dd_to_string(DD{0x1.7e43c8800759cp+996, 0x0.0p+0}, 32) == "1.0000000000000000525047602552044e+300") && ok;
    ok = check(dd_to_string(DD{0x1.4000000000000p+0, 0x0.0p+0}, 2) == "1.3e+00") && ok;
    ok = check(dd_to_string(DD{-0x1.4000000000000p+0, 0x0.0p+0}, 2) == "-1.3e+00") && ok;
    ok = check(dd_to_string(DD{0x1.3000000000000p+3, 0x0.0p+0}, 1) == "1e+01") && ok;
    ok = check(dd_to_string(DD{0x1.999999999999ap-4, 0x0.0p+0}, 34) == "1.000000000000000055511151231257827e-01") && ok;
    ok = check(dd_to_string(DD{0x0.0p+0, 0x0.0p+0}, 34) == "0") && ok;
    ok = check(dd_to_string(DD{0x1.0000000000000p+0, -0x0.0000000000001p-1022}, 34) == "1.000000000000000000000000000000000e+00") && ok;
    ok = check(dd_to_string(DD{0x1.fffffffffffffp+1023, 0x0.0000000000001p-1022}, 34) == "1.797693134862315708145274237317044e+308") && ok;
    ok = check(dd_to_string(DD{0x1.fffffffffffffp+1023, -0x0.0000000000001p-1022}, 34) == "1.797693134862315708145274237317044e+308") && ok;
    ok = check(dd_to_string(DD{-0x1.fffffffffffffp+1023, 0x0.0000000000001p-1022}, 34) == "-1.797693134862315708145274237317044e+308") && ok;
    ok = check(dd_to_string(DD{0x0.0000000000001p-1022, -0x1.fffffffffffffp+1023}, 34) == "-1.797693134862315708145274237317044e+308") && ok;
    ok = check(dd_to_string(DD{0x1.0000000000000p+0, -0x1.0000000000000p+0}, 34) == "0") && ok;
    ok = check(dd_to_string(DD{0x0.0p+0, -0x0.0000000000001p-1022}, 34) == "-4.940656458412465441765687928682214e-324") && ok;
    ok = check(dd_to_string(DD{0x1.0000000000000p+0, 0x1.0000000000000p-54}, 32) == "1.0000000000000000555111512312578e+00") && ok;
    ok = check(dd_to_string(DD{0x1.2000000000000p+3, 0x1.0000000000000p-1}, 1) == "1e+01") && ok;
    ok = check(dd_to_string(DD{0x1.4e718d7d7625ap+664, 0x1.56e1fc2f8f359p-997}, 34) == "9.999999999999999697331222125103617e+199") && ok;
    const double inf=std::numeric_limits<double>::infinity();
    const double nan=std::numeric_limits<double>::quiet_NaN();
    ok = check(std::isnan((DD(0.)/DD(0.)).hi)) && ok;
    ok = check(std::isinf((DD(1.)/DD(0.)).hi)) && ok;
    ok = check((DD(1.)/DD(inf)).hi==0.) && ok;
    ok = check(std::isnan((DD(inf)/DD(inf)).hi)) && ok;
    ok = check(std::isinf(dd_pow(DD(0.), -1LL).hi)) && ok;
    ok = check(dd_pow(DD(0.), 0LL).hi==1.) && ok;
    ok = check(std::isinf(dd_pow(DD(-0.), -3LL).hi) && std::signbit(dd_pow(DD(-0.), -3LL).hi)) && ok;
    ok = check(dd_pow(DD(-0.), 3LL).hi==0. && std::signbit(dd_pow(DD(-0.), 3LL).hi)) && ok;
    ok = check(dd_pow(DD(-inf), -3LL).hi==0. && std::signbit(dd_pow(DD(-inf), -3LL).hi)) && ok;
    ok = check(std::isnan(dd_pow(DD(-2.), DD(.5)).hi)) && ok;
    ok = check(dd_to_string(DD(nan))=="nan") && ok;
    ok = check(dd_to_string(DD(-inf))=="-inf") && ok;
    if (!ok) return 1;
    std::cout << "H2.2 arithmetic/format tests: " << checks << " checks passed\n";
}
