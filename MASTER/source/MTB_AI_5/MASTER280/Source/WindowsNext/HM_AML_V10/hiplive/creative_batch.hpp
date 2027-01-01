#pragma once
// Shared wire layout. Neighbouring lanes read contiguous inputs and write
// contiguous predictions. One workgroup shares each head's coefficient stream.
struct MtbInputs {
 float xyz[3][256];
 short q[12][120];
 float scale[12];
};
struct MtbOutputs {float value[12][256];};
struct MtbBatch {MtbInputs in;MtbOutputs out;unsigned width;};
static_assert(sizeof(MtbInputs)==6000&&sizeof(MtbOutputs)==12288,"GPU ABI");
#ifndef MTB_DEVICE_INLINE
#define MTB_DEVICE_INLINE inline
#endif
MTB_DEVICE_INLINE float mtb_predict_lane(const MtbInputs& in,unsigned head,unsigned tid){
 float axis[3][8];
 for(unsigned dim=0;dim<3;++dim){
  float x=2.f*in.xyz[dim][tid]-1.f;
  axis[dim][0]=1.f;axis[dim][1]=x;
  for(unsigned i=2;i<8;++i)axis[dim][i]=2.f*x*axis[dim][i-1]-axis[dim][i-2];
 }
 float sum=0;unsigned k=0;
 for(unsigned n=0;n<=7;++n)
  for(unsigned a=0;a<=n;++a)
   for(unsigned b=0;b<=n-a;++b)
    sum+=float(in.q[head][k++])*axis[0][a]*axis[1][b]*axis[2][n-a-b];
 return sum*in.scale[head];
}
#undef MTB_DEVICE_INLINE
