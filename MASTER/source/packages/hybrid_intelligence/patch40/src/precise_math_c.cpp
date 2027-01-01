#include "mtbx/hi/precise_math_c.h"
#include "mtbx/hi/precise_math.hpp"
#include <cstring>
#include <span>

namespace {
using mtbx::hi::precise::DD;
DD in(mtb_dd a) noexcept { return {a.hi, a.lo}; }
mtb_dd out(DD a) noexcept { return {a.hi, a.lo}; }
std::span<const double> view(const double* v, size_t n) noexcept {
    return v && n ? std::span<const double>(v, n) : std::span<const double>{};
}
}  // namespace

namespace P = mtbx::hi::precise;
extern "C" {
mtb_dd mtb_dd_add(mtb_dd a, mtb_dd b) { return out(in(a) + in(b)); }
mtb_dd mtb_dd_sub(mtb_dd a, mtb_dd b) { return out(in(a) - in(b)); }
mtb_dd mtb_dd_mul(mtb_dd a, mtb_dd b) { return out(in(a) * in(b)); }
mtb_dd mtb_dd_div(mtb_dd a, mtb_dd b) { return out(in(a) / in(b)); }
mtb_dd mtb_dd_sqrt(mtb_dd a) { return out(P::dd_sqrt(in(a))); }
mtb_dd mtb_dd_exp(mtb_dd a) { return out(P::dd_exp(in(a))); }
mtb_dd mtb_dd_log(mtb_dd a) { return out(P::dd_log(in(a))); }
mtb_dd mtb_dd_expm1(mtb_dd a) { return out(P::dd_expm1(in(a))); }
mtb_dd mtb_dd_log1p(mtb_dd a) { return out(P::dd_log1p(in(a))); }
mtb_dd mtb_dd_powi(mtb_dd base, long long n) { return out(P::dd_pow(in(base), n)); }
mtb_dd mtb_dd_pow(mtb_dd base, mtb_dd e) { return out(P::dd_pow(in(base), in(e))); }
mtb_dd mtb_dd_hypot(mtb_dd a, mtb_dd b) { return out(P::dd_hypot(in(a), in(b))); }
mtb_dd mtb_dd_norm2(const double* v, size_t n) { return out(P::dd_norm2(view(v, n))); }
mtb_dd mtb_dd_sum(const double* v, size_t n) { return out(P::sum_dd(view(v, n))); }
mtb_dd mtb_dd_dot(const double* a, const double* b, size_t n) {
    return out(P::dot_dd(view(a, n), view(b, n)));
}
size_t mtb_dd_to_string(mtb_dd a, int digits, char* buf, size_t cap) {
    try {
        const std::string s = P::dd_to_string(in(a), digits);
        if (buf && cap) {
            const size_t k = s.size() < cap - 1 ? s.size() : cap - 1;
            std::memcpy(buf, s.data(), k);
            buf[k] = '\0';
        }
        return s.size();
    } catch (...) {
        if (buf && cap) buf[0] = '\0';
        return 0;
    }
}
}
