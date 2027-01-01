#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace mtb::audio::preview_detail {
// Source channels stay interleaved in their codec's native order.
// File and buffered timeline previews share this stereo routing policy.
struct StereoMatrix {
 struct Gains{float left=0,right=0;};
 std::array<Gains,8> gains{};
 bool prepare(unsigned channels,std::uint32_t mask,bool vorbis_order=false){
  if(channels==1||channels==2)return true;
  // For unlabelled recordings assume quad, 5.1 back or 7.1 respectively.
  // Never reinterpret an explicit, incompatible speaker assignment.
  // Imported WAVE files can carry other explicit layouts at the same
  // channel count. Never infer these from channel count alone. Vorbis
  // has its own channel order and does not use a WAVE speaker mask.
  switch(channels){
   case 4:
    if(!mask)mask=0x33;
    if(mask!=0x33&&mask!=0x603&&mask!=0x107&&mask!=0xf)return false;
    break;
   case 6:
    if(!mask)mask=0x3f;
    // 5.1 back/side, 6.0, 6.0 front, hexagonal, 3.1.2
    if(mask!=0x3f&&mask!=0x60f&&mask!=0x707&&mask!=0x6c3&&
       mask!=0x137&&mask!=0x500f)return false;
    break;
   case 8:
    if(!mask)mask=0x63f;
    // 7.1, 7.1 wide back/side, octagonal, 5.1.2, cube
    if(mask!=0x63f&&mask!=0xff&&mask!=0x6cf&&mask!=0x737&&
       mask!=0x503f&&mask!=0x2d033)return false;
    break;
   default:return false;
  }
  // WAVEFORMATEXTENSIBLE stores channels in ascending speaker-bit order.
  // Normalise each side for coherent full-scale input, once per open.
  constexpr float k=0.70710678f;
  constexpr Gains speakers[]={
   {1,0},{0,1},{k,k},{.5f,.5f}, // front L/R, centre, LFE
   {k,0},{0,k},{k,0},{0,k},     // back L/R, front wide L/R
   {.5f,.5f},{k,0},{0,k},{},    // back centre, side L/R, unused top centre
   {k,0},{},{0,k},              // top front L/R
   {k,0},{},{0,k}               // top back L/R
  };
  Gains sum;
  unsigned index=0;
  for(auto gain:speakers){
   if(mask&1u){
    if(index>=channels)return false;
    gains[index++]=gain;
    sum.left+=gain.left;sum.right+=gain.right;
   }
   mask>>=1;
  }
  if(index!=channels||mask||sum.left<=0||sum.right<=0)return false;
  for(unsigned c=0;c<channels;++c){
   gains[c].left/=sum.left;gains[c].right/=sum.right;
  }
  // Vorbis 5.1 and 7.1 place centre between front L/R and LFE last.
  // The paired side and rear speakers use the same gain on their side.
  if(vorbis_order&&channels>=6){
   std::swap(gains[1],gains[2]);
   std::rotate(gains.begin()+3,gains.begin()+4,gains.begin()+channels);
  }
  return true;
 }
};
}
