// Stable C ABI over the unchanged HM AML V10 runtime for Rust, Go and Python.
// Buffer ownership: the caller owns `args` and `out`; nothing is allocated for
// the caller and no pointer is retained after return.
//   return  1 = ok, values written (count in *n_out)
//           0 = module rejected the input (see mtb_hm_last_error)
//          -1 = out buffer too small (*n_out = required count)
//          -2 = invalid pointer
#include "runtime.hpp"
#include <cstddef>
#include <cstring>
#include <string>

namespace { thread_local std::string last_error; }

extern "C" {
long mtb_hm_cxx_standard(void) { return __cplusplus; }
int mtb_hm_abi_version(void) { return 1; }

int mtb_hm_run(unsigned id, const double *args, size_t n_args, double *out, size_t cap, size_t *n_out) {
  last_error.clear(); // every call starts clean, including the -2 path (review N5)
  if (!n_out || (n_args && !args) || (cap && !out)) { last_error = "invalid pointer"; return -2; }
  try {
    auto r = mtb::math10::run(id, mtb::math10::Values(args, args + n_args));
    if (!r.ok) { last_error = r.error; *n_out = 0; return 0; }
    *n_out = r.values.size();
    if (r.values.size() > cap) return -1;
    if (!r.values.empty()) std::memcpy(out, r.values.data(), r.values.size() * sizeof(double));
    return 1;
  } catch (...) {
    last_error = "exception";
    *n_out = 0;
    return 0;
  }
}

const char *mtb_hm_last_error(void) { return last_error.c_str(); }
}
