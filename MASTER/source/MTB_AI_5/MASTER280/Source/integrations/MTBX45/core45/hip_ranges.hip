#include <hip/hip_runtime.h>
#include "mixed.hpp"
namespace mtb::physics45 {
namespace {
__global__ void upper_end(const double *lo, const double *hi, unsigned *out,
                          unsigned count, unsigned requested) {
  unsigned i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i >= count)
    return;
  if (warpSize != requested) {
    out[i] = 0;
    return;
  }
  unsigned a = i + 1, b = count;
  while (a < b) {
    unsigned m = a + (b - a) / 2;
    if (interval_le(lo[m],hi[i]))
      a = m + 1;
    else
      b = m;
  }
  out[i] = a;
}
struct Scratch {
  void *p = nullptr;
  ~Scratch() {
    if (p)
      hipFree(p);
  }
};
} // namespace
// Explicit opt-in only. A wrong wave width yields rejected boundaries and CPU
// fallback.
bool hip_ranges(const double *lo, const double *hi, unsigned *ends, unsigned n,
                unsigned wave) {
  if (!n || n > 4096 || (wave != 32 && wave != 64))
    return false;
  Scratch tmp;
  auto bytes = n * sizeof(double);
  if (hipMalloc(&tmp.p, 2 * bytes + n * sizeof(unsigned)) != hipSuccess)
    return false;
  auto a = static_cast<double *>(tmp.p);
  auto b = a + n;
  auto c = reinterpret_cast<unsigned *>(b + n);
  if (hipMemcpy(a, lo, bytes, hipMemcpyHostToDevice) != hipSuccess ||
      hipMemcpy(b, hi, bytes, hipMemcpyHostToDevice) != hipSuccess)
    return false;
  hipLaunchKernelGGL(upper_end, dim3((n + 127) / 128), dim3(128), 0, 0, a, b, c,
                     n, wave);
  return hipGetLastError() == hipSuccess &&
         hipMemcpy(ends, c, n * sizeof(unsigned), hipMemcpyDeviceToHost) ==
             hipSuccess;
}
} // namespace mtb::physics45
