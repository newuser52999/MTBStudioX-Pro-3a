// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#pragma once
#include "mtb_midpoint_weights.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>
namespace mtb::ai::generators {
struct Midpoint{bool ok=false,used_student=false;std::size_t width=0,height=0;std::vector<float> rgb;};
// Supplied global motion vectors (pixels from first to second frame).
// Native bilinear motion compensation remains the default. The optional
// learned residual has empirical held-out evidence, not per-image ground truth.
inline Midpoint interpolate_midpoint(const std::vector<float>& first,const std::vector<float>& second,
    std::size_t width,std::size_t height,double dx,double dy,bool use_student=false){
 Midpoint out;
 if(!width||!height||width>512||height>512||!std::isfinite(dx)||!std::isfinite(dy)||std::abs(dx)>32||std::abs(dy)>32)return out;
 const auto size=width*height*3;
 if(size>32u*1024u*1024u/(2*sizeof(double)+sizeof(float))||first.size()!=size||second.size()!=size)return out;
 for(const auto* frame:{&first,&second})for(float v:*frame)if(!std::isfinite(v)||v<0||v>1)return out;
 // Avoid extrapolating the student outside its trained global-motion domain.
 out.used_student=use_student&&std::abs(dx)<=5&&std::abs(dy)<=5;
 out.width=width;out.height=height;
 if(dx==0&&dy==0&&first==second)return {true,false,width,height,first};
 std::vector<double> a(size),b(size);
 const auto warp=[&](const std::vector<float>& in,std::vector<double>& dst,double tx,double ty){
  for(std::size_t y=0;y<height;++y)for(std::size_t x=0;x<width;++x){
   const double xx=std::clamp(x+tx,0.,double(width-1)),yy=std::clamp(y+ty,0.,double(height-1));
   const auto x0=static_cast<std::size_t>(xx),y0=static_cast<std::size_t>(yy);
   const auto x1=(std::min)(x0+1,width-1),y1=(std::min)(y0+1,height-1);
   const double fx=xx-x0,fy=yy-y0;
   for(unsigned c=0;c<3;++c){
    const auto sample=[&](std::size_t i,std::size_t j){return in[(j*width+i)*3+c];};
    dst[(y*width+x)*3+c]=(1-fy)*((1-fx)*sample(x0,y0)+fx*sample(x1,y0))+fy*((1-fx)*sample(x0,y1)+fx*sample(x1,y1));
   }
  }
 };
 warp(first,a,-dx*.5,-dy*.5);warp(second,b,dx*.5,dy*.5);
 out.rgb.resize(size);
 for(std::size_t y=0;y<height;++y)for(std::size_t x=0;x<width;++x)for(unsigned c=0;c<3;++c){
  const auto idx=(y*width+x)*3+c;
  double base=(a[idx]+b[idx])*.5,value=base;
  if(out.used_student){
   std::size_t k=0;double correction=0;
   for(const auto* frame:{&a,&b})for(int j=-2;j<=2;++j)for(int i=-2;i<=2;++i){
    const auto yy=std::clamp(static_cast<int>(y)+j,0,static_cast<int>(height)-1);
    const auto xx=std::clamp(static_cast<int>(x)+i,0,static_cast<int>(width)-1);
    correction+=midpoint_coefficients[k++]*((*frame)[(static_cast<std::size_t>(yy)*width+static_cast<std::size_t>(xx))*3+c]-base);
   }
   value+=correction*midpoint_scale;
  }
  out.rgb[idx]=static_cast<float>(std::clamp(value,0.,1.));
 }
 out.ok=true;return out;
}
} // namespace mtb::ai::generators
