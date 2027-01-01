/* MTB Patch 40 - C interface to the double-double maths in precise_math.hpp.
   One implementation: these functions call the C++ header; Rust and any other
   language link to this instead of re-implementing the maths. */
#ifndef MTBX_HI_PRECISE_MATH_C_H
#define MTBX_HI_PRECISE_MATH_C_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mtb_dd { double hi; double lo; } mtb_dd;
mtb_dd mtb_dd_add(mtb_dd a, mtb_dd b);
mtb_dd mtb_dd_sub(mtb_dd a, mtb_dd b);
mtb_dd mtb_dd_mul(mtb_dd a, mtb_dd b);
mtb_dd mtb_dd_div(mtb_dd a, mtb_dd b);
mtb_dd mtb_dd_sqrt(mtb_dd a);
mtb_dd mtb_dd_exp(mtb_dd a);
mtb_dd mtb_dd_log(mtb_dd a);
mtb_dd mtb_dd_expm1(mtb_dd a);
mtb_dd mtb_dd_log1p(mtb_dd a);
mtb_dd mtb_dd_powi(mtb_dd base, long long n);
mtb_dd mtb_dd_pow(mtb_dd base, mtb_dd e);
mtb_dd mtb_dd_hypot(mtb_dd a, mtb_dd b);
mtb_dd mtb_dd_norm2(const double* v, size_t n);
mtb_dd mtb_dd_sum(const double* v, size_t n);
mtb_dd mtb_dd_dot(const double* a, const double* b, size_t n);
/* Writes up to cap-1 chars plus NUL; returns the full length (like snprintf). */
size_t mtb_dd_to_string(mtb_dd a, int digits, char* out, size_t cap);
#ifdef __cplusplus
}
#endif
#endif
