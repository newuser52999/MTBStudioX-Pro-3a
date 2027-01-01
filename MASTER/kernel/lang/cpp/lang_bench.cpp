// C++ caller for the cross-language suite (build as C++20 or C++26, link any
// libmtb_hm.so build). Same workloads, data and output format as the Rust,
// Go and Python callers.
//   lang_bench MODE   MODE = all | startup
// CSV: lang,caller_std,lib_std,test,median,p95,unit,hi_hex,lo_hex
#include "mtbx/hi/precise_math_c.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
long mtb_hm_cxx_standard(void);
int mtb_hm_run(unsigned, const double *, size_t, double *, size_t, size_t *);
}

static std::vector<double> data(size_t n) {
  std::vector<double> v(n);
  for (size_t i = 0; i < n; ++i)
    v[i] = std::ldexp(double(std::int64_t((i * 2654435761ull) % 9973) - 4986), int(i % 61) - 30);
  return v;
}
static std::uint64_t bits(double d) { std::uint64_t b; std::memcpy(&b, &d, 8); return b; }
// Independent double-double accumulation (TwoSum), not the library code.
static void native_sum(const std::vector<double> &v, double &hi, double &lo) {
  double s = 0, c = 0;
  for (double x : v) {
    const double t = s + x, bp = t - s, e = (s - (t - bp)) + (x - bp);
    s = t; c += e;
  }
  hi = s + c; lo = c - (hi - s);
}
template <class F> static std::pair<double, double> stats(int reps, F f) {
  std::vector<double> t;
  for (int r = 0; r < reps; ++r) {
    auto a = std::chrono::steady_clock::now(); f();
    t.push_back(std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - a).count());
  }
  std::sort(t.begin(), t.end());
  return {t[t.size() / 2], t[std::min(t.size() - 1, size_t(t.size() * 0.95))]};
}

int main(int argc, char **argv) {
  const std::string mode = argc > 1 ? argv[1] : "all";
  const long caller = __cplusplus, lib = mtb_hm_cxx_standard();
  auto row = [&](const char *test, double med, double p95, const char *unit, double hi, double lo) {
    std::printf("cpp,%ld,%ld,%s,%.4g,%.4g,%s,%016llx,%016llx\n", caller, lib, test, med, p95, unit,
                (unsigned long long)bits(hi), (unsigned long long)bits(lo));
  };
  double out[4]; size_t n = 0;
  if (mode == "startup") { const double x0 = 0.5; if (mtb_hm_run(9, &x0, 1, out, 4, &n) != 1) return 3; row("startup_call", 0, 0, "-", out[0], out[1]); return 0; }
  volatile double sink = 0;
  int bad = 0;
  const int batch = 10000;
  auto [cm, cp] = stats(30, [&] {
    for (int i = 0; i < batch; ++i) { const double x = i * 1e-4; bad += mtb_hm_run(9, &x, 1, out, 4, &n) != 1; sink = sink + out[1]; }
  });
  if (bad) { std::fprintf(stderr, "mtb_hm_run failed %d times\n", bad); return 3; }
  row("call_mod9", cm / batch, cp / batch, "ns/call", out[0], out[1]);
  const auto v = data(10'000'000);
  mtb_dd r{};
  auto [fm, fp] = stats(7, [&] { r = mtb_dd_sum(v.data(), v.size()); });
  row("ffi_dd_sum_1e7", fm / 1e6, fp / 1e6, "ms", r.hi, r.lo);
  double hi = 0, lo = 0;
  auto [nm, np] = stats(7, [&] { native_sum(v, hi, lo); });
  row("native_dd_sum_1e7", nm / 1e6, np / 1e6, "ms", hi, lo);
  return 0;
}
