// © 2026 MTBSTUDIOX
#pragma once
#include <cfloat>
namespace mtb::physics45 {
#if defined(__HIPCC__) || defined(__HIP__)
__host__ __device__
#endif
    inline bool interval_le(double a, double b) {
  // Narrow only ordinary finite values. Refine ties in the original units.
  if ((a >= FLT_MIN || a <= -FLT_MIN) && (b >= FLT_MIN || b <= -FLT_MIN) &&
      a >= -FLT_MAX && a <= FLT_MAX && b >= -FLT_MAX && b <= FLT_MAX) {
    float x = static_cast<float>(a), y = static_cast<float>(b);
    if (x != y)
      return x < y;
  }
  return a <= b;
}
} // namespace mtb::physics45
