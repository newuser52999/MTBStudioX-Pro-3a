#pragma once
// Fixed y and z are folded into eight Chebyshev coefficients on the host.
struct MtbShadeInput {float x[256];float q[8];};
struct MtbShadeOutput {float values[256];};
struct MtbShadeBatch {MtbShadeInput in;MtbShadeOutput out;unsigned width;};
static_assert(sizeof(MtbShadeBatch)==2084);
#ifndef MTB_CURVE_INLINE
#define MTB_CURVE_INLINE inline
#endif
MTB_CURVE_INLINE float mtb_shade_lane(const MtbShadeInput& in,unsigned i){
 const float x=2.f*in.x[i]-1.f;
 float b1=0,b2=0;
 for(int k=7;k>0;--k){
  const float b=2.f*x*b1-b2+in.q[k];b2=b1;b1=b;
 }
 return x*b1-b2+in.q[0];
}
#undef MTB_CURVE_INLINE
