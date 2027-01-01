#pragma once
#ifdef MTB_HM23_OFFLINE
#include "mtb_h30_math.hpp"
#endif
// MTB LSR original CPU reference path tracer. No external source code.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>
namespace mtb::lsr {
struct Vec3 {
 double x=0,y=0,z=0;
 Vec3 operator+(Vec3 b)const{return {x+b.x,y+b.y,z+b.z};}
 Vec3 operator-(Vec3 b)const{return {x-b.x,y-b.y,z-b.z};}
 Vec3 operator*(double s)const{return {x*s,y*s,z*s};}
 Vec3 operator/(double s)const{return {x/s,y/s,z/s};}
 Vec3 mul(Vec3 b)const{return {x*b.x,y*b.y,z*b.z};}
};
inline double dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline Vec3 cross(Vec3 a,Vec3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline Vec3 unit(Vec3 v){
 // Scale before squaring, including subnormal inputs and vectors whose
 // Euclidean length is larger than the largest representable double.
 if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z))return {0,0,1};
 const double scale=(std::max)({std::abs(v.x),std::abs(v.y),std::abs(v.z)});
 if(!(scale>0))return {0,0,1};
 const Vec3 scaled=v/scale;
 return scaled/std::sqrt(dot(scaled,scaled));
}
struct Ray{Vec3 origin,direction;};
struct Material{Vec3 albedo{0.8,0.8,0.8};Vec3 emission{};};
struct Sphere{Vec3 center;double radius=1;Material material;};
struct Hit {double t=0;Vec3 point,normal;Material material;};
inline bool intersect(const Ray& ray,const Sphere& sphere,double near_t,double far_t,Hit& hit){
 if(!(sphere.radius>0)||!std::isfinite(sphere.radius)||!(far_t>near_t))return false;
 const Vec3 original_oc=ray.origin-sphere.center;
 const auto exact_difference=[](double origin,double center,double offset){
  return std::abs(origin)>=std::abs(center)?origin-offset==center:offset+center==origin;
 };
 Vec3 oc=original_oc;
 double radius=sphere.radius;
 // Keep squared spatial quantities representable when the whole local
 // geometry is extremely small or large. Preserve the original ray units.
 const double spatial_max=(std::max)({std::abs(oc.x),std::abs(oc.y),std::abs(oc.z),radius});
 if(!std::isfinite(spatial_max))return false;
 int spatial_exponent=0;
 if(spatial_max<std::ldexp(1.0,-500)||spatial_max>std::ldexp(1.0,500)){
  // A distant ray may cross two centre planes at exactly the same
  // parameter while the third direction disappears during scaling.
  // Compare transverse travel in mantissa space BEFORE scaling the radius.
  // Require a normal, exact crossing time and a binary-power main speed.
  if(spatial_max>0x1p500 && radius<=spatial_max*0x1p-550 &&
     exact_difference(ray.origin.x,sphere.center.x,oc.x) &&
     exact_difference(ray.origin.y,sphere.center.y,oc.y) &&
     exact_difference(ray.origin.z,sphere.center.z,oc.z)){
   const double o[]={oc.x,oc.y,oc.z},v[]={ray.direction.x,ray.direction.y,ray.direction.z};
   // For an exact axial crossing, spatial normalization can erase even
   // the linear radius. If the transverse offset is on one axis, compare
   // represented lengths directly. The two true roots round to the same
   // normal binary64 crossing time (radius/axial distance <= 2^-550).
   for(int i=0;i<3;++i){
    const int j=(i+1)%3,k=(i+2)%3;
    if(v[i]==0 || !std::isfinite(v[i]) || v[j]!=0 || v[k]!=0 ||
       (o[j]!=0 && o[k]!=0) || std::abs(o[i])!=spatial_max)continue;
    int se;
    if(std::frexp(std::abs(v[i]),&se)!=0.5)continue;
    const double t=-o[i]/v[i];
    if(!std::isnormal(t) || std::fma(t,v[i],o[i])!=0)continue;
    if(t<near_t || t>far_t || std::abs(o[j])>radius || std::abs(o[k])>radius)return false;
    const double fraction=(o[j]!=0?o[j]:o[k])/radius;
    const double along=std::sqrt((1.-std::abs(fraction))*(1.+std::abs(fraction)));
    double n[3]{};
    n[i]=-std::copysign(along,v[i]);
    n[j]=o[j]/radius;n[k]=o[k]/radius;
    const Vec3 point{std::fma(t,v[0],ray.origin.x),std::fma(t,v[1],ray.origin.y),std::fma(t,v[2],ray.origin.z)};
    if(!std::isfinite(point.x)||!std::isfinite(point.y)||!std::isfinite(point.z))return false;
    hit={t,point,unit({n[0],n[1],n[2]}),sphere.material};
    return true;
   }
   for(int i=0;i<3;++i){
    if(o[i]!=0 || v[i]==0 || !std::isfinite(v[i]))continue;
    const int j=(i+1)%3,k=(i+2)%3;
    const double speed=std::abs(v[j]);
    int se;
    if(!std::isfinite(speed)||std::frexp(speed,&se)!=0.5 ||
       std::abs(v[k])!=speed || std::abs(o[j])!=std::abs(o[k]) ||
       ((v[j]==v[k])!=(o[j]==o[k])) || std::abs(v[i])>speed*0x1p-540)continue;
    const double t=-o[j]/v[j];
    if(!std::isnormal(t))continue;
    if(t<near_t || t>far_t)return false;
    int te,ve,re;
    const double tm=std::frexp(std::abs(t),&te);
    const double vm=std::frexp(std::abs(v[i]),&ve);
    const double rm=std::frexp(radius,&re);
    const int shift=te+ve-re;
    // Distance is |t*v[i]| / sqrt(1 + (v[i]/speed)^2 / 2).
    // The correction is below 2^-1080. Unequal binary64 products
    // near this boundary differ by at least 2^-107 in relative terms.
    if(shift>=2)return false;
    const double limit=std::scalbn(rm,-(std::max)(shift,-60));
    if(shift>=-60 && std::fma(tm,vm,-limit)>0)return false;
    const double fraction=shift < -60 ? std::scalbn(tm*vm/rm,shift) : tm*vm/limit;
    const double along=std::sqrt((std::max)(0.,std::fma(-fraction,fraction,1.))*0.5);
    double n[3]{};
    n[i]=std::copysign(fraction,t)*std::copysign(1.,v[i]);
    n[j]=-std::copysign(along,v[j]);n[k]=-std::copysign(along,v[k]);
    const Vec3 point{std::fma(t,v[0],ray.origin.x),std::fma(t,v[1],ray.origin.y),std::fma(t,v[2],ray.origin.z)};
    if(!std::isfinite(point.x)||!std::isfinite(point.y)||!std::isfinite(point.z))return false;
    hit={t,point,unit({n[0],n[1],n[2]}),sphere.material};
    return true;
   }
  }
  std::frexp(spatial_max,&spatial_exponent);
  oc={std::scalbn(oc.x,-spatial_exponent),std::scalbn(oc.y,-spatial_exponent),std::scalbn(oc.z,-spatial_exponent)};
  radius=std::scalbn(radius,-spatial_exponent);
  if(!(radius>0))return false;
 }
 // Binary normalization before forming coefficients avoids losing a small
 // sphere term even when the direction's squared magnitude is normal.
 Vec3 direction=ray.direction;
 if(!std::isfinite(direction.x)||!std::isfinite(direction.y)||!std::isfinite(direction.z))return false;
 const double magnitude=(std::max)({std::abs(direction.x),std::abs(direction.y),std::abs(direction.z)});
 if(!(magnitude>0))return false;
 int direction_exponent=0;
 // Ordinary unit-scale directions need no exponent adjustment.
 const bool ordinary=spatial_exponent==0 && radius>=0x1p-60 && spatial_max<=0x1p60 && magnitude>=0x1p-30 && magnitude<=0x1p30;
 if(!ordinary){
 std::frexp(magnitude,&direction_exponent);
 direction={std::scalbn(direction.x,-direction_exponent),std::scalbn(direction.y,-direction_exponent),std::scalbn(direction.z,-direction_exponent)};
 }
 double a=dot(direction,direction);
 double b=dot(oc,direction);
 // Factor the largest coordinate's difference of squares before summing
 // the remaining squares, preserving small offsets near the sphere surface.
 Vec3 absolute{std::abs(oc.x),std::abs(oc.y),std::abs(oc.z)};
 if(absolute.y>absolute.x)std::swap(absolute.x,absolute.y);
 if(absolute.z>absolute.x)std::swap(absolute.x,absolute.z);
 double c=std::fma(absolute.y,absolute.y,std::fma(absolute.z,absolute.z,(absolute.x-radius)*(absolute.x+radius)));
 if(!(a>0)||!std::isfinite(a)||!std::isfinite(b)||!std::isfinite(c))return false;
 const double scale=(std::max)({a,std::abs(b),std::abs(c)});
 int exponent=0;
 if(!ordinary){
 std::frexp(scale,&exponent);
 a=std::scalbn(a,-exponent);b=std::scalbn(b,-exponent);c=std::scalbn(c,-exponent);
 }
 if(!(a>0))return false;
 const double ac=a*c;
 double discriminant=std::fma(b,b,-ac)+std::fma(-a,c,ac);
 // A compensated coefficient discriminant cannot recover radius information
 // already rounded out of c. Near cancellation, use the geometric identity
 // b*b-a*c = a*r*r - |oc cross direction|^2 in the same binary scale.
 if(std::abs(discriminant)<=0.125*((std::max)(b*b,std::abs(ac)))){
  const int half=exponent/2;
  const auto scaled=[](Vec3 v,int e){if(!e)return v;return Vec3{std::scalbn(v.x,e),std::scalbn(v.y,e),std::scalbn(v.z,e)};};
  const Vec3 o=scaled(oc,-half),d=scaled(direction,half-exponent);
  const auto diff_product=[](double x,double y,double z,double w){
   const double zw=z*w;return std::fma(x,y,-zw)+std::fma(-z,w,zw);
  };
  const Vec3 perpendicular{diff_product(o.y,d.z,o.z,d.y),diff_product(o.z,d.x,o.x,d.z),diff_product(o.x,d.y,o.y,d.x)};
  const double scaled_radius=half?std::scalbn(radius,-half):radius;
  const double radius_squared=exponent==0?radius*radius:std::scalbn(scaled_radius*scaled_radius,2*half-exponent);
  const double perpendicular_squared=dot(perpendicular,perpendicular);
  discriminant=std::fma(a,radius_squared,-perpendicular_squared);
  // Both squared terms can vanish for a tiny sphere far from the ray
  // origin. Do not accept a false tangent when the scaled linear terms
  // prove a miss. Preserve the existing path for ambiguous grazing cases.
  [[maybe_unused]] bool linear_classified=false;
  if(radius_squared==0.0 && perpendicular_squared==0.0){
   // Squaring or exponent adjustment can erase both terms. For an
   // exactly axis-aligned original ray, classify using linear transverse
   // coordinates before any scaling. Avoid feeding rounded all-zero
   // coefficients into the HM reducer as if they were exact evidence.
   const Vec3 d0=ray.direction;
   const bool x=d0.x!=0.0,y=d0.y!=0.0,z=d0.z!=0.0;
   // A stationary coordinate outside the sphere proves a miss even
   // when the other two coordinates travel diagonally. The original
   // transverse distance can survive when both scaled squares vanish.
   if(int(x)+int(y)+int(z)==2){
    const double stationary=!x?original_oc.x:(!y?original_oc.y:original_oc.z);
    if(std::abs(stationary)>sphere.radius)return false;
    // If the two moving coordinates have equal absolute speeds and
    // exactly equal signed local offsets, their planar cross product
    // is exactly zero. The stationary distance then proves classification.
    // Do not send underflowed zero products to the HM reducer in this case.
    const double d1=x?d0.x:d0.y,d2=z?d0.z:d0.y;
    const double o1=x?original_oc.x:original_oc.y,o2=z?original_oc.z:original_oc.y;
    if(std::abs(d1)==std::abs(d2) && (d1<0?-o1:o1)==(d2<0?-o2:o2) &&
       exact_difference(ray.origin.x,sphere.center.x,original_oc.x)&&
       exact_difference(ray.origin.y,sphere.center.y,original_oc.y)&&
       exact_difference(ray.origin.z,sphere.center.z,original_oc.z))linear_classified=true;
   }
   if(int(x)+int(y)+int(z)==1){
    const Vec3 p0{x?0.0:original_oc.x,y?0.0:original_oc.y,z?0.0:original_oc.z};
    const double offset=(std::max)({std::abs(p0.x),std::abs(p0.y),std::abs(p0.z)});
    if(int(p0.x!=0.0)+int(p0.y!=0.0)+int(p0.z!=0.0)<=1){
     if(offset>sphere.radius)return false;
     linear_classified=true;
    }else{
     const double m=(std::max)(sphere.radius,offset);
     const Vec3 p=p0/m;
     const double r=sphere.radius/m,rr=r*r;
     const double tolerance=16.0*std::numeric_limits<double>::epsilon();
     if(dot(p,p)>rr*(1.0+tolerance))return false;
     linear_classified=dot(p,p)<rr*(1.0-tolerance);
    }
   }
  }
  if(radius_squared==0.0 && perpendicular_squared==0.0 &&
     scaled_radius>=std::numeric_limits<double>::min()){
   const double m=(std::max)({scaled_radius,std::abs(perpendicular.x),
      std::abs(perpendicular.y),std::abs(perpendicular.z)});
   const Vec3 p=perpendicular/m;
   const double r=scaled_radius/m;
   const double rr=std::scalbn(a*r*r,2*half-exponent);
   if(dot(p,p)>rr*(1.0+16.0*std::numeric_limits<double>::epsilon()))return false;
  }
#ifdef MTB_HM23_OFFLINE
  namespace hm=mtb::ai::creative::h30;
  // Preserve the general ray equation, direction scaling and clipping.
  if(hm::active && !linear_classified && std::isfinite(discriminant) &&
     std::abs(discriminant)<=16*std::numeric_limits<double>::epsilon()*
       (std::max)(a*radius_squared,perpendicular_squared)){
   const double u[]{a,perpendicular.x,perpendicular.y,perpendicular.z};
   const double v[]{radius_squared,-perpendicular.x,-perpendicular.y,-perpendicular.z};
   discriminant=hm::reduce(hm::h::Operation::Dot,u,4,v);
  }
#endif
 }
 if(!(discriminant>=0)||!std::isfinite(discriminant))return false;
 const double sd=std::sqrt(discriminant),q=-b-std::copysign(sd,b);
 // When the roots are close, direct subtraction is well conditioned; c/q
 // would reintroduce the rounded coefficient that lost the sphere radius.
 double t0,t1;
 if(sd<=0.5*std::abs(b)){const double center=-b/a,delta=sd/a;t0=center-delta;t1=center+delta;}
 else{t0=q==0?-b/a:q/a;t1=q==0?t0:c/q;}
 if(t1<t0)std::swap(t0,t1);
 if(spatial_exponent!=direction_exponent){
  const auto original_t=[&](double root){
   const double t=std::scalbn(root,spatial_exponent-direction_exponent);
   // A nonzero root that cannot even be represented as a nonzero double
   // is not a valid zero-distance intersection.
   return t==0&&root!=0?std::numeric_limits<double>::quiet_NaN():t;
  };
  t0=original_t(t0);t1=original_t(t1);
 }
 const auto valid=[&](double t){return std::isfinite(t)&&t>=near_t&&t<=far_t;};
 double t=valid(t0)?t0:t1;
 if(!valid(t))return false;
 // Avoid rounding the product before cancellation against a distant origin.
 const Vec3 point{std::fma(ray.direction.x,t,ray.origin.x),std::fma(ray.direction.y,t,ray.origin.y),std::fma(ray.direction.z,t,ray.origin.z)};
 // An otherwise valid parameter can place the hit outside binary64 world
 // coordinates. Reject it before mutating the caller's output.
 if(!std::isfinite(point.x)||!std::isfinite(point.y)||!std::isfinite(point.z))return false;
 hit.t=t;hit.point=point;
 // Recover the radial vector before world-coordinate rounding. Only use the
 // local calculation when origin-center was exact (FastTwoSum residual zero).
 Vec3 radial=hit.point-sphere.center;
 if(exact_difference(ray.origin.x,sphere.center.x,original_oc.x)&&
    exact_difference(ray.origin.y,sphere.center.y,original_oc.y)&&
    exact_difference(ray.origin.z,sphere.center.z,original_oc.z)){
  radial={std::fma(ray.direction.x,t,original_oc.x),std::fma(ray.direction.y,t,original_oc.y),std::fma(ray.direction.z,t,original_oc.z)};
 }
 hit.normal=unit(radial/sphere.radius);hit.material=sphere.material;
 return true;
}
inline bool nearest_hit(const Ray& r,const std::vector<Sphere>& scene,double near_t,double far_t,Hit& result){
 bool found=false;Hit h;
 for(const auto& sphere:scene)if(intersect(r,sphere,near_t,far_t,h)){found=true;far_t=h.t;result=h;}
 return found;
}
struct Rng {
 std::uint32_t state=1;
 explicit Rng(std::uint32_t seed=1):state(seed?seed:1){}
 std::uint32_t next(){std::uint32_t v=state;v^=v<<13;v^=v>>17;v^=v<<5;state=v;return v;}
 double uniform(){return (next()+0.5)/4294967296.0;}
};
inline Vec3 cosine_hemisphere(Vec3 normal,Rng& rng){
 constexpr double pi=3.14159265358979323846;
 double angle=2*pi*rng.uniform(),u=rng.uniform(),r=std::sqrt(u);
 Vec3 n=unit(normal);
 Vec3 helper=std::abs(n.z)<0.9?Vec3{0,0,1}:Vec3{1,0,0};
 Vec3 tangent=unit(cross(helper,n)),bitangent=cross(n,tangent);
 return unit(tangent*(r*std::cos(angle))+bitangent*(r*std::sin(angle))+n*std::sqrt(1-u));
}
inline Vec3 trace(Ray ray,const std::vector<Sphere>& scene,Rng& rng,unsigned max_bounces=8,Vec3 sky={0.03,0.05,0.09}, double units=1.0){
 if(!std::isfinite(units)||units<=0||!(units*0.0001>0))return {};
 const double eps=units*0.0001;
 Vec3 radiance{},throughput{1,1,1};
 max_bounces=(std::min)(max_bounces,64u);
 for(unsigned bounce=0;bounce<max_bounces;++bounce){
  Hit hit;
  if(!nearest_hit(ray,scene,eps,std::numeric_limits<double>::max(),hit)){
   return radiance+throughput.mul(sky);
  }
  radiance=radiance+throughput.mul(hit.material.emission);
  auto albedo=hit.material.albedo;
  if(!(std::isfinite(albedo.x)&&std::isfinite(albedo.y)&&std::isfinite(albedo.z)))break;
  albedo.x=std::clamp(albedo.x,0.0,1.0);albedo.y=std::clamp(albedo.y,0.0,1.0);albedo.z=std::clamp(albedo.z,0.0,1.0);
  throughput=throughput.mul(albedo);
  if(bounce>=3){
   double survive=std::clamp((std::max)({throughput.x,throughput.y,throughput.z}),0.05,0.95);
   if(rng.uniform()>survive)break;
   throughput=throughput/survive;
  }
  ray={hit.point+hit.normal*eps,cosine_hemisphere(hit.normal,rng)};
 }
 return radiance;
}
inline Vec3 pixel(unsigned x,unsigned y,unsigned w,unsigned h,const std::vector<Sphere>& scene,std::uint32_t seed,unsigned samples=16,double units=1.0){
 if(!w||!h||!samples)return {};
 Rng rng(seed);Vec3 sum{};
 for(unsigned i=0;i<samples;++i){
  double u=(x+rng.uniform())/w,v=(y+rng.uniform())/h;
  auto direction=unit(Vec3{(2*u-1)*double(w)/h,1-2*v,-1.5});
  sum=sum+trace({{0,0,0},direction},scene,rng,8,{0.03,0.05,0.09},units);
 }
 return sum/double(samples);
}
} // namespace mtb::lsr

