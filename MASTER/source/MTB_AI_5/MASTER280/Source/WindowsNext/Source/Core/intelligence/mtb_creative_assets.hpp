// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Bounded original asset generators. Existing v1 generator API remains available.
#pragma once
#include "../mtb_shared_pool.hpp"
#include "mtb_procedural_dispatch.hpp"
#include "mtb_creative_weights.hpp"
#include "mtb_generator_runtime.hpp"
#include "mtb_h30_math.hpp"
#if __cplusplus >= 202002L || (defined(_MSVC_LANG) && _MSVC_LANG >= 202002L)
#include "../../../HM_AML_V10/native/include/mtb/core/error_metrics.hpp"
#endif
#include <queue>
#include <functional>
#include <vector>
#include <utility>

namespace mtb::ai::creative {
// Inputs here are finite, nonnegative normalized controls or RMS values.
inline double control_error(double a,double b){
#if __cplusplus >= 202002L || (defined(_MSVC_LANG) && _MSVC_LANG >= 202002L)
 return mtb::math::core::measure_error(a,b).abs_error;
#else
 return std::abs(a-b);
#endif
}
// Damped residual correction. Preserve the accepted student's contribution,
// except where rounding would change an integer recipe choice.
inline double reconcile_control(double learned,double exact,bool discrete){
 const double error=control_error(learned,exact);
 if(error==0)return exact;
 const double weight=(std::min)(.25,1e-7/error);
 const double v=std::fma(weight,learned-exact,exact);
 if(discrete)for(unsigned n:{3u,7u,8u,9u,12u,16u,80u})
  if(std::lround(n*v)!=std::lround(n*exact))return exact;
 return v;
}
using Mode=generators::Mode;
using Evidence=generators::Evidence;
using V3=std::array<double,3>;
inline V3 add(V3 a,V3 b){return {a[0]+b[0],a[1]+b[1],a[2]+b[2]};}
inline V3 sub(V3 a,V3 b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
inline V3 mul(V3 a,double b){return {a[0]*b,a[1]*b,a[2]*b};}
inline double dot(V3 a,V3 b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
inline V3 cross(V3 a,V3 b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
inline V3 normal(V3 a){const double square=dot(a,a);if(!std::isfinite(square))return h30::normal3(a);const double l=std::sqrt(square);
 // Resolve only ambiguous offline normals through the existing HM 2.3 adapter.
 // Keep ordinary normals and the real-time path on their original arithmetic.
 if(h30::active&&std::abs(l-1e-12)<=16*std::numeric_limits<double>::epsilon()*1e-12)
  return h30::normal3(a);
 return l>1e-12?mul(a,1/l):V3{0,1,0};}
inline float unit(double a){return static_cast<float>(std::clamp(a,0.,1.));}
inline double mix(double a,double b,double f){return a+(b-a)*f;}
struct Eval{
 const Bank& bank;Mode mode;Evidence& e;
 double check(Head h,const Input& v,double candidate)const{
  const double exact=reference(h,v),delta=std::abs(candidate-exact);
  if(mode==Mode::VerifiedStudent&&std::isfinite(delta)&&delta<=tolerance){++e.student_samples;e.max_accepted_error=(std::max)(e.max_accepted_error,delta);return candidate;}
  ++e.native_samples;return exact;
 }
 double operator()(Head h,const Input& v)const{return check(h,v,mode==Mode::VerifiedStudent?predict(bank[static_cast<std::size_t>(h)],v):0);}
};
inline unsigned wrap(int x,unsigned n){const int a=x%static_cast<int>(n);return static_cast<unsigned>(a<0?a+static_cast<int>(n):a);}
inline double hash2(unsigned x,unsigned y,std::uint64_t seed){seed^=0xc2b2ae3d27d4eb4full*(x+1ull);seed^=0x9e3779b97f4a7c15ull*(y+1ull);return random01(seed);}
inline double smooth(double t){return t*t*t*(10+t*(-15+6*t));}
inline double tile_noise(double u,double v,unsigned px,unsigned py,std::uint64_t seed){
 u-=std::floor(u);v-=std::floor(v);const double x=u*px,y=v*py;
 const int ix=static_cast<int>(std::floor(x)),iy=static_cast<int>(std::floor(y));
 const double fx=smooth(x-ix),fy=smooth(y-iy);
 const auto h=[&](int a,int b){return hash2(wrap(a,px),wrap(b,py),seed);};
 return mix(mix(h(ix,iy),h(ix+1,iy),fx),mix(h(ix,iy+1),h(ix+1,iy+1),fx),fy);
}
inline double fbm(double u,double v,unsigned base,std::uint64_t seed){
 double sum=0,w=1,total=0;for(unsigned k=0;k<4;++k){sum+=w*tile_noise(u,v,base<<k,base<<k,seed+137*k);total+=w;w*=.5;}return sum/total;
}
// Conservative octave attenuation as sample footprint approaches Nyquist.
// Value-noise is not strictly bandlimited; this suppresses its high bands.
inline double band_weight(double f){return 1-smooth(std::clamp((f-.25)/.25,0.,1.));}
inline double filtered_noise(double u,double v,unsigned px,unsigned py,std::uint64_t seed,std::size_t w,std::size_t h){
 const auto a=band_weight((std::max)(px/double(w-1),py/double(h-1)));
 // Fully filtered octaves are exactly the constant midpoint.
 if(a==0.)return .5;
 return .5+a*(tile_noise(u,v,px,py,seed)-.5);
}
inline double filtered_fbm(double u,double v,unsigned base,std::uint64_t seed,std::size_t w,std::size_t h){
 double sum=0,weight=1,total=0;for(unsigned k=0;k<4;++k){sum+=weight*filtered_noise(u,v,base<<k,base<<k,seed+137*k,w,h);total+=weight;weight*=.5;}
 return sum/total;
}
inline double sinc(double x){return std::abs(x)<1e-8?1.:std::sin(x)/x;}
inline double harmonic_filter(double fu,double fv,std::size_t w,std::size_t h){
 // Exact average of a sinusoid over one separable box footprint, combined
 // with the existing Nyquist cutoff. Negative side lobes are suppressed.
 const double x=fu/double(w-1),y=fv/double(h-1);
 return (std::max)(0.,sinc(pi*x)*sinc(pi*y))*band_weight((std::max)(std::abs(x),std::abs(y)));
}
template<class Height> inline double horizon_visibility(Height&& height,int x,int y,std::size_t w,std::size_t h,double dx,double dy){
 const double center=height(x,y);double sum=0;
 constexpr int dirs[8][2]={{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1},{0,-1},{1,-1}};
 for(auto& dir:dirs){double slope=0;
  for(int step:{1,2,4}){const int i=step*dir[0],j=step*dir[1];
   const double distance=std::hypot(i/double(w-1),j/double(h-1));
   const double relative=height(x+i,y+j)-center-.5*(dx*i+dy*j);
   slope=(std::max)(slope,.035*relative/distance);}
  sum+=1/(1+slope*slope);
 }return sum/8;
}
inline double variance_roughness(double rough,V3 average){
 // Normal-vector length retains subpixel angular spread; bounded variance proxy.
 const double length=std::clamp(std::sqrt(dot(average,average)),0.,1.);
 const double alpha=rough*rough;
 return std::sqrt(std::sqrt(std::clamp(alpha*alpha+.25*(1-length),.00000625,1.)));
}
enum class MaterialKind : std::uint8_t {Stone,BrushedMetal,Wood,Fabric};
struct Material{
 bool ok=false;std::size_t width=0,height=0;mtb::memory::CreativeBuffer<float> base_color,normal,roughness,metallic,occlusion,height_map;
 Evidence evidence;
};
inline Material material(const Bank& bank,MaterialKind kind,std::size_t w,std::size_t h,double style,std::uint64_t seed,Mode mode=Mode::Native,bool quality=false){
 Material out;if(kind>MaterialKind::Fabric||w<8||h<8||w>512||h>512||!valid(style)||!generators::valid_mode(mode))return out;
 const auto n=w*h;out.width=w;out.height=h;out.base_color.resize(3*n);out.normal.resize(3*n);out.roughness.resize(n);
 out.metallic.resize(n);out.occlusion.resize(n);out.height_map.resize(n);Eval eval{bank,mode,out.evidence};
 for(std::size_t y=0;y<h;++y)for(std::size_t x=0;x<w;++x){
  const auto p=y*w+x;
  if(x==w-1||y==h-1){
   const auto src=(y==h-1?0:y)*w+(x==w-1?0:x);
   out.height_map[p]=out.height_map[src];out.roughness[p]=out.roughness[src];out.metallic[p]=out.metallic[src];
   for(unsigned c=0;c<3;++c)out.base_color[p*3+c]=out.base_color[src*3+c];
   continue;
  }
  const double u=x/double(w-1),v=y/double(h-1),macro=quality?filtered_fbm(u,v,4,seed,w,h):fbm(u,v,4,seed),grain=quality?filtered_noise(u,v,64,64,seed+1,w,h):tile_noise(u,v,64,64,seed+1);
  double shape=macro,grainDetail=grain,rough=.7;V3 lo{},hi{};double metal=0;
  switch(kind){
  case MaterialKind::Stone:shape=.65*macro+.35*(1-std::abs(2*macro-1));lo={.12,.105,.09};hi={.67,.59,.48};rough=.92;break;
  case MaterialKind::BrushedMetal:grainDetail=quality?filtered_noise(u,v,64,4,seed+2,w,h):tile_noise(u,v,64,4,seed+2);shape=.68*macro+.32*grainDetail;lo={.23,.26,.30};hi={.80,.83,.87};rough=.34;metal=1;break;
  case MaterialKind::Wood:{double a=1;
   if(quality){const double du=.5/(w-1),dv=.5/(h-1);
    const auto f=[&](double x0,double y0){return filtered_fbm(x0,y0,4,seed,w,h);};
    a=harmonic_filter(6+.65*(f(u+du,v)-f(u-du,v))/(2*du),2+.65*(f(u,v+dv)-f(u,v-dv))/(2*dv),w,h);}
   shape=.5+.5*a*std::sin(2*pi*(6*u+2*v+.65*macro));lo={.16,.065,.025};hi={.64,.34,.12};rough=.72;break;}
  case MaterialKind::Fabric:shape=.5+.5*(quality?harmonic_filter(16,16,w,h):1.)*std::sin(2*pi*16*u)*std::sin(2*pi*16*v);lo={.045,.08,.15};hi={.30,.46,.68};rough=.95;break;
  }
  const double elevation=eval(Head::Height,{shape,grainDetail,style});
  out.height_map[p]=unit(elevation);out.roughness[p]=unit(std::clamp(eval(Head::Roughness,{macro,grainDetail,rough}),.05,1.));
  out.metallic[p]=static_cast<float>(metal);
  for(unsigned c=0;c<3;++c)out.base_color[p*3+c]=unit(mix(lo[c],hi[c],std::clamp(.75*shape+.25*grain,0.,1.))*(.82+.18*style));
 }
 // Wrap across unique samples; normals encoded in [-1,1] tangent space, +Z.
 const auto hsample=[&](int x,int y){return double(out.height_map[wrap(y,static_cast<unsigned>(h-1))*w+wrap(x,static_cast<unsigned>(w-1))]);};
 proc::Buffer gradients;
 const bool filtered=quality&&proc::run(gradients,ScharrXY,n,[&](std::size_t k,double* z){
  const int u=int((k%w)%(w-1)),v=int((k/w)%(h-1));unsigned j=0;
  for(int row=-1;row<=1;++row)for(int col=-1;col<=1;++col)
   if(row||col)z[j++]=hsample(u+col,v+row);
 });
 for(std::size_t y=0;y<h;++y)for(std::size_t x=0;x<w;++x){
  const int u=static_cast<int>(x%(w-1)),v=static_cast<int>(y%(h-1));const auto p=y*w+x;
  double dx=filtered?gradients[p*8]:hsample(u+1,v)-hsample(u-1,v),dy=filtered?gradients[p*8+1]:hsample(u,v+1)-hsample(u,v-1);
  // Rotationally balanced 3x3 derivative (Scharr-style), same periodic seam.
  if(quality&&!filtered){dx=(3*(hsample(u+1,v-1)-hsample(u-1,v-1))+10*dx+3*(hsample(u+1,v+1)-hsample(u-1,v+1)))/16;
   dy=(3*(hsample(u-1,v+1)-hsample(u-1,v-1))+10*dy+3*(hsample(u+1,v+1)-hsample(u+1,v-1)))/16;}
  const auto nor=normal({-3*dx*(quality?(w-1)/127.:1.),-3*dy*(quality?(h-1)/127.:1.),1});
  for(unsigned c=0;c<3;++c)out.normal[p*3+c]=static_cast<float>(nor[c]);
  const double center=hsample(u,v),avg=.25*(hsample(u+1,v)+hsample(u-1,v)+hsample(u,v+1)+hsample(u,v-1));
  const double legacy=eval(Head::Occlusion,{std::clamp(4*std::abs(avg-center),0.,1.),std::clamp(std::hypot(dx,dy)*3,0.,1.),style});
  out.occlusion[p]=unit(quality?mix(legacy,horizon_visibility(hsample,u,v,w,h,dx,dy),.7):legacy);
 }
 if(quality)for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
  V3 n{};const auto p=y*w+x;
  for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i){
   const auto at=wrap(int(y%(h-1))+j,unsigned(h-1))*w+wrap(int(x%(w-1))+i,unsigned(w-1));
   const double weight=(i==0?2.:1.)*(j==0?2.:1.)/16.;
   for(unsigned k=0;k<3;++k)n[k]+=weight*out.normal[3*at+k];}
  const double length=std::sqrt(dot(n,n));if(length<1-1e-7)out.roughness[p]=unit(variance_roughness(out.roughness[p],n));
 }
 out.ok=true;return out;
}
struct Cinematic{bool ok=false;std::size_t width=0,height=0,frames=0;unsigned fps=0;mtb::memory::CreativeBuffer<float> rgb,depth;mtb::memory::CreativeBuffer<std::uint8_t> object;Evidence evidence;};
struct Sphere{V3 center;double radius;V3 color;};
inline double hit_sphere(V3 o,V3 d,const Sphere& s){
 const auto oc=sub(o,s.center);const double b=dot(oc,d);
#ifdef MTB_HM24_CREATIVE
 // Cinematic rays are unit directions. Preserve the existing open lower bound.
 constexpr double miss=std::numeric_limits<double>::infinity();
 if(!(s.radius>0.)||!std::isfinite(s.radius)||!std::isfinite(b))return miss;
 const auto projected=[&]() noexcept {
   const double x=std::fma(-b,d[0],oc[0]),y=std::fma(-b,d[1],oc[1]),z=std::fma(-b,d[2],oc[2]);
   const double perp=std::hypot(x,y,z);
   if(!(perp<=s.radius))return miss;
   const double half=s.radius*std::sqrt(((s.radius-perp)/s.radius)*(1+perp/s.radius));
   const double near_t=-b-half,far_t=-b+half;
   if(near_t>1e-5)return near_t;
   return far_t>1e-5 && std::isfinite(far_t)?far_t:miss;
 };
 if(s.radius>0x1p500 || s.radius<0x1p-500 ||
    (std::max)({std::abs(oc[0]),std::abs(oc[1]),std::abs(oc[2])})>0x1p500)return projected();
#endif
 const double c=dot(oc,oc)-s.radius*s.radius;
#ifdef MTB_HM24_CREATIVE
 const double bb=b*b;
 if(std::abs(bb-c)<=64*std::numeric_limits<double>::epsilon()*(bb+std::abs(c)))return projected();
#endif
 return h30::ray_hit(b,c);
}
struct LightDiskSample{double x,y,weight;};
inline constexpr std::array<LightDiskSample,7> disk_light_samples{{
 {0,0,.25},{.816496580927726,0,.125},{.408248290463863,.7071067811865475,.125},
 {-.408248290463863,.7071067811865475,.125},{-.816496580927726,0,.125},
 {-.408248290463863,-.7071067811865475,.125},{.408248290463863,-.7071067811865475,.125}}};
// Projected solid angle approximation. Only attenuate ambient light.
template<std::size_t N> inline double ambient_access(V3 pos,V3 n,const std::array<Sphere,N>& scene,int id){
 double access=1;
 for(std::size_t j=0;j<N;++j)if(int(j)!=id){
  const auto v=sub(scene[j].center,pos);
  const double d2=dot(v,v),r=scene[j].radius;
  if(d2>1e-12)access*=1-.78*std::clamp(dot(n,v)/std::sqrt(d2),0.,1.)*(std::min)(1.,r*r/d2);
 }
 return access;
}
using LightRays=std::array<V3,disk_light_samples.size()>;
inline LightRays light_rays(V3 light,double angular=.09){
 const auto tangent=normal(cross(light,std::abs(light[1])<.9?V3{0,1,0}:V3{1,0,0}));
 const auto bitangent=cross(light,tangent);LightRays rays{};
 for(unsigned i=0;i<rays.size();++i){const auto x=disk_light_samples[i];rays[i]=normal(add(light,mul(add(mul(tangent,x.x),mul(bitangent,x.y)),angular)));}
 return rays;
}
template<std::size_t N> inline double light_visibility(V3 pos,V3 n,const LightRays& rays,const std::array<Sphere,N>& scene,int id){
 const auto origin=add(pos,mul(n,.001));double value=0;
 for(unsigned i=0;i<rays.size();++i){
  bool blocked=false;for(unsigned j=0;j<N;++j)if(int(j)!=id&&std::isfinite(hit_sphere(origin,rays[i],scene[j]))){blocked=true;break;}
  if(!blocked)value+=disk_light_samples[i].weight;
 }return std::clamp(value,0.,1.);
}
template<std::size_t N> inline double light_visibility(V3 pos,V3 n,V3 light,const std::array<Sphere,N>& scene,int id,double angular=.09){
 return light_visibility(pos,n,light_rays(light,angular),scene,id);
}
// Isotropic GGX/Smith/Schlick direct-light response. Bounded preview
// tone mapping, not a production spectral/path-traced renderer.
inline double ggx_specular(V3 n,V3 l,V3 v,double rough){
 const double nl=std::clamp(dot(n,l),0.,1.),nv=std::clamp(dot(n,v),0.,1.);
 if(nl<=0||nv<=0)return 0.;const auto h=normal(add(l,v));
 const double nh=std::clamp(dot(n,h),0.,1.),vh=std::clamp(dot(v,h),0.,1.);
 const double a=std::clamp(rough,.08,1.),a2=a*a*a*a;
 // Algebraically equivalent positive denominator: avoids 1-minus-1 cancellation.
 const double nh2=nh*nh,d0=(1-nh)*(1+nh)+a2*nh2,d=a2/(pi*d0*d0);
 const auto gden=[&](double x){return x+std::sqrt(a2+(1-a2)*x*x);};
 const double q=1-vh,q2=q*q,f=.04+.96*q2*q2*q;
 return d*f/(gden(nl)*gden(nv));
}
struct PreviewCamera{V3 eye,forward,right,up;};
inline PreviewCamera preview_camera(double phase,bool motion){
 if(!motion)return {{0,.08,-4.5},{0,0,1},{1,0,0},{0,1,0}};
 const V3 eye{.30*std::sin(phase),.08+.08*std::sin(2*phase),-4.5+.12*(1-std::cos(phase))};
 const auto forward=h30::normal3(sub(V3{.04,.04,2.1},eye));const auto right=h30::normal3(cross(V3{0,1,0},forward));
 return {eye,forward,right,cross(forward,right)};
}
inline Cinematic cinematic_impl(const Bank& bank,std::size_t w,std::size_t h,std::size_t frames,unsigned fps,double style,double orbit,Mode mode,bool explicit_phase=false,double phase0=0,double delta=0,bool physical=false,bool camera_motion=false){
 Cinematic out;if(w<8||h<8||w>512||h>512||frames<1||frames>48||fps<1||fps>60||!valid(style)||!valid(orbit)||!generators::valid_mode(mode)||!std::isfinite(phase0)||!std::isfinite(delta))return out;
 constexpr std::size_t bytes_per=4*sizeof(float)+1;
 if(frames>generators::output_budget/(w*h*bytes_per))return out;
 out.width=w;out.height=h;out.frames=frames;out.fps=fps;const auto n=w*h*frames;
 out.rgb.resize(3*n);out.depth.resize(n);out.object.resize(n);Eval eval{bank,mode,out.evidence};
 const auto light=h30::normal3({-.5,.8,-.5});const auto rays=light_rays(light);
 for(std::size_t f=0;f<frames;++f){
  const double phase=explicit_phase?phase0+f*delta:(f+1==frames?0:2*pi*f/(frames-1));
  const auto camera=preview_camera(phase,camera_motion);const auto eye=camera.eye;
  const std::array<Sphere,3> scene{{
   {{-.62+.65*orbit*std::cos(phase),-.10+.18*std::sin(phase),1.5+.35*std::sin(phase)},.73,{.72,.23,.09}},
   {{.74-.42*orbit*std::cos(phase),-.23,2.6+.30*std::cos(phase)},.59,{.12,.56,.77}},
   {{.10+.36*std::sin(phase),.35,3.3},.44,{.54,.66,.20}}
  }};
  for(std::size_t y=0;y<h;++y)for(std::size_t x=0;x<w;++x){
   const double u=(2*(x+.5)/w-1)*w/double(h)*.48,v=(1-2*(y+.5)/h)*.48;
   const auto ray=camera_motion?add(camera.forward,add(mul(camera.right,u),mul(camera.up,v))):V3{u,v,1};
   const auto d=normal(ray);
   double t=std::numeric_limits<double>::infinity();int id=-1;
   for(unsigned j=0;j<scene.size();++j){const double q=hit_sphere(eye,d,scene[j]);if(q<t){t=q;id=static_cast<int>(j);}}
   if(d[1]<-1e-5){const auto q=(-.98-eye[1])/d[1];if(q>0&&q<t&&q<20){t=q;id=3;}}
   V3 color{.13+.18*(1+d[1]),.22+.26*(1+d[1]),.34+.30*(1+d[1])};
   const auto p=(f*h+y)*w+x;out.object[p]=id<0?0:static_cast<std::uint8_t>(id+1);out.depth[p]=unit(std::isfinite(t)?t/20:1);
   if(id>=0){
    const auto pos=add(eye,mul(d,t));V3 nrm{};V3 base{};double rough=.65;
    if(id<3){nrm=normal(sub(pos,scene[id].center));base=scene[id].color;rough=.25+.6*style;}
    else {nrm={0,1,0};double q=.5+.5*std::cos(pi*pos[0])*std::cos(pi*pos[2]);
     if(physical){
      // Integrate both diagonal frequencies over a linearized pixel footprint.
      const double scale=(-.98-eye[1])*.96/(ray[1]*h);
      const auto attenuation=[&](V3 axis,double sign){
       const double delta=scale*(axis[0]+sign*axis[2]-axis[1]*(ray[0]+sign*ray[2])/ray[1]);
       const double a=.5*pi*delta;
       return std::abs(a)<1e-6?1.:std::sin(a)/a;
      };
      const auto wave=[&](double sign){
       return std::cos(pi*(pos[0]+sign*pos[2]))*attenuation(camera_motion?camera.right:V3{1,0,0},sign)
         *attenuation(camera_motion?camera.up:V3{0,1,0},sign);
      };
      q=.5+.25*(wave(1)+wave(-1));
     }base={.17+.26*q,.18+.24*q,.20+.21*q};}
    bool shadow=false;if(!physical)for(unsigned j=0;j<scene.size();++j)if(int(j)!=id&&std::isfinite(hit_sphere(add(pos,mul(nrm,.001)),light,scene[j])))shadow=true;
    const double visibility=physical?light_visibility(pos,nrm,rays,scene,id):shadow?0.:1.;
    const double shade=eval(Head::Shade,{std::clamp(dot(nrm,light),0.,1.),1-rough,1-visibility});
    const double distance=std::clamp(t/20,0.,1.);
    const double air=eval(Head::Fog,{physical?distance*distance:distance,physical?1.:.8,style});
    // Physical shading never consumes the legacy highlight.
    const double spec=physical?0.:std::pow(std::clamp(dot(nrm,normal(sub(light,d))),0.,1.),6+65*(1-rough))*.32*(shadow?0:1);
    const double strength=shadow?.45:1;
    const double ambient=physical?ambient_access(pos,nrm,scene,id):1.;
    const double nl=physical?std::clamp(dot(nrm,light),0.,1.):0.;
    const double g=physical?ggx_specular(nrm,light,mul(d,-1),rough):0.;
    for(unsigned c=0;c<3;++c){
     double lit=base[c]*shade*strength+spec;
     if(physical){
      const double radiance=.18*ambient*base[c]+(.08+.92*visibility)*2.5*nl*(.96*base[c]/pi+g);
      lit=mix(radiance/(1+radiance),base[c]*shade,.12);
     }
     color[c]=mix(color[c],std::clamp(lit,0.,1.),air);
    }
   }
   for(unsigned c=0;c<3;++c)out.rgb[p*3+c]=unit(color[c]);
  }
 }
 out.ok=true;return out;
}
inline Cinematic cinematic(const Bank& bank,std::size_t w,std::size_t h,std::size_t frames,unsigned fps,double style,double orbit,Mode mode=Mode::Native){
 if(w>256||h>256||frames<2)return {};
 return cinematic_impl(bank,w,h,frames,fps,style,orbit,mode);
}
// Reuse the existing renderer one supersampled frame at a time. Full output
// plus the one 2x2 source frame must fit in the existing 32 MiB budget.
// Five-point Gauss-Legendre rule for the mean over the open shutter.
inline constexpr std::array<double,5> shutter_nodes{-.906179845938664,-.5384693101056831,0.,.5384693101056831,.906179845938664};
inline constexpr std::array<double,5> shutter_weights{.11846344252809454,.23931433524968324,64./225,.23931433524968324,.11846344252809454};
inline double movie_motion_phase(double phase){return phase-.16*std::sin(phase);}
inline double movie_style(double base,double t){t=std::clamp(t,0.,1.);return std::clamp(base*(.82+.18*std::sin(pi*smooth(t)))+.08*t,0.,1.);}
inline Cinematic cinematic_quality(const Bank& bank,std::size_t w,std::size_t h,std::size_t frames,unsigned fps,double style,double orbit,Mode mode,
 bool physical=false,bool continuous=false,std::size_t first=0,std::size_t total=0,bool motion_blur=false,bool style_curve=false){
 constexpr std::size_t bytes_per=4*sizeof(float)+1;
 if(w<8||h<8||w>256||h>256||frames<2||frames>48||frames+4>generators::output_budget/(w*h*bytes_per)||
  (continuous&&(total<2||first>=total||frames>total-first))||(style_curve&&!continuous))return {};
 Cinematic out;out.width=w;out.height=h;out.frames=frames;out.fps=fps;
 const auto n=w*h*frames;out.rgb.resize(n*3);out.depth.resize(n);out.object.resize(n);
 for(std::size_t f=0;f<frames;++f){
  const double phase=continuous?2*pi*(first+f)/(total-1):(f+1==frames?0:2*pi*f/(frames-1));
  const double exposure=motion_blur?pi/(continuous?total-1:frames-1):0.;
  const unsigned temporal=motion_blur?shutter_nodes.size():1;
  for(unsigned sample=0;sample<temporal;++sample){
  // Center depth and object IDs retain their exact spatial supersampling
  // meaning, while RGB integrates shutter samples in linear color space.
  const double offset=motion_blur?shutter_nodes[sample]*exposure*.5:0.;
  const auto frame_style=style_curve?movie_style(style,(phase+offset)/(2*pi)):style;
  const double motion=style_curve?movie_motion_phase(phase+offset):phase+offset;
  auto hi=cinematic_impl(bank,w*2,h*2,1,fps,frame_style,orbit,mode,true,motion,0,physical,style_curve);if(!hi.ok)return {};
  out.evidence.student_samples+=hi.evidence.student_samples;out.evidence.native_samples+=hi.evidence.native_samples;
  out.evidence.max_accepted_error=(std::max)(out.evidence.max_accepted_error,hi.evidence.max_accepted_error);
  proc::Buffer resolved;
  const bool gpu=proc::run(resolved,ResolveRGB,w*h*3,[&](std::size_t k,double* z){
   const auto pixel=k/3,base=3*(4*w*(pixel/w)+2*(pixel%w))+k%3;
   z[0]=out.rgb[f*w*h*3+k];z[1]=float(motion_blur?.25*shutter_weights[sample]:.25);
   z[2]=hi.rgb[base];z[3]=hi.rgb[base+3];z[4]=hi.rgb[base+6*w];z[5]=hi.rgb[base+6*w+3];
  });
  if(gpu)for(std::size_t k=0;k<w*h*3;++k)out.rgb[f*w*h*3+k]=float(resolved[6*k]);
  for(std::size_t y=0;y<h;++y)for(std::size_t x=0;x<w;++x){
   const auto i=(f*h+y)*w+x;float closest=2;
   for(unsigned dy=0;dy<2;++dy)for(unsigned dx=0;dx<2;++dx){
    const auto j=(2*y+dy)*2*w+2*x+dx;
    if(!gpu)for(unsigned k=0;k<3;++k)out.rgb[3*i+k]+=float(motion_blur?.25*shutter_weights[sample]:.25)*hi.rgb[3*j+k];
    if(hi.depth[j]<closest){closest=hi.depth[j];if(sample==temporal/2)out.object[i]=hi.object[j];}
   }if(sample==temporal/2)out.depth[i]=closest;
  }
  }
 }out.ok=true;return out;
}
struct Stage{
 bool ok=false;std::size_t width=0,height=0;mtb::memory::CreativeBuffer<float> floor;
 mtb::memory::CreativeBuffer<std::uint8_t> walkable,clearance,prop;
 mtb::memory::CreativeBuffer<std::uint32_t> rooms,route,via_objective,nav_indices;
 mtb::memory::CreativeBuffer<std::array<unsigned,2>> room_links;
 mtb::memory::CreativeBuffer<std::array<float,3>> nav_vertices;
 std::uint32_t spawn=0,objective=0,exit=0;Evidence evidence;
};
inline auto clearance_mask(const Stage& st){
 mtb::memory::CreativeBuffer<std::uint8_t> c(st.width*st.height);
 for(std::size_t y=1;y+1<st.height;++y)for(std::size_t x=1;x+1<st.width;++x){
  bool ok=true;for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i)
   ok&=st.walkable[static_cast<std::size_t>(static_cast<int>(y)+j)*st.width+static_cast<std::size_t>(static_cast<int>(x)+i)]!=0;
  c[y*st.width+x]=ok?1:0;
 }
 return c;
}
inline mtb::memory::CreativeBuffer<std::uint8_t> reachable(const Stage& st,const mtb::memory::CreativeBuffer<std::uint8_t>& mask,std::uint32_t start){
 mtb::memory::CreativeBuffer<std::uint8_t> seen(mask.size());if(start>=mask.size()||!mask[start])return seen;
 mtb::memory::CreativeBuffer<std::uint32_t> q{start};seen[start]=1;
 for(std::size_t i=0;i<q.size();++i)generators::neighbors(q[i],st.width,st.height,[&](auto p){
  if(!seen[p]&&mask[p]&&std::abs(double(st.floor[q[i]])-double(st.floor[p]))<=.10){seen[p]=1;q.push_back(p);}
 });
 return seen;
}
inline bool anchors_reachable(Stage& st){
 st.clearance=clearance_mask(st);const auto seen=reachable(st,st.clearance,st.spawn);
 return std::all_of(st.rooms.begin(),st.rooms.end(),[&](auto p){return p<seen.size()&&seen[p];});
}
// Multi-source wavefront distance to the closest blocked cell (L1 grid).
inline mtb::memory::CreativeBuffer<unsigned> obstacle_distance(const Stage& st){
 const auto n=st.walkable.size();if(!st.width||!st.height||st.width>128||st.height>128||n!=st.width*st.height)return {};
 mtb::memory::CreativeBuffer<unsigned> d(n,static_cast<unsigned>(n));mtb::memory::CreativeBuffer<std::uint32_t> q;q.reserve(n);
 for(std::uint32_t i=0;i<n;++i)if(!st.walkable[i]){d[i]=0;q.push_back(i);}
 for(std::size_t i=0;i<q.size();++i)generators::neighbors(q[i],st.width,st.height,[&](auto v){
  if(d[v]>d[q[i]]+1){d[v]=d[q[i]]+1;q.push_back(v);}
 });return d;
}
inline void edt_line(const unsigned* f,unsigned* out,unsigned n){
 // Intersection abscissae of equal-curvature parabolas. n <= 128.
 if(!f||!out||!n||n>128)return;
 std::array<unsigned,128> site{};std::array<double,129> boundary{};
 unsigned k=0;boundary[0]=-std::numeric_limits<double>::infinity();boundary[1]=std::numeric_limits<double>::infinity();
 for(unsigned q=1;q<n;++q){
  double sep=0;for(;;){const auto p=site[k];sep=(double(f[q])+q*q-double(f[p])-p*p)/(2.*(q-p));
   if(k==0||sep>boundary[k])break;--k;}
  ++k;site[k]=q;boundary[k]=sep;boundary[k+1]=std::numeric_limits<double>::infinity();
 }
 k=0;for(unsigned q=0;q<n;++q){while(boundary[k+1]<q)++k;const int dx=int(q)-int(site[k]);out[q]=f[site[k]]+unsigned(dx*dx);}
}
inline mtb::memory::CreativeBuffer<double> euclidean_obstacle_distance(const Stage& st){
 const auto w=st.width,h=st.height;if(!w||!h||w>128||h>128||st.walkable.size()!=w*h)return {};
 constexpr unsigned inf=65535;std::array<unsigned,128> a{},b{};mtb::memory::CreativeBuffer<unsigned> field(w*h);
 for(unsigned y=0;y<h;++y){for(unsigned x=0;x<w;++x)a[x]=st.walkable[y*w+x]?inf:0;
  edt_line(a.data(),b.data(),unsigned(w));for(unsigned x=0;x<w;++x)field[y*w+x]=b[x];}
 mtb::memory::CreativeBuffer<double> result(w*h);for(unsigned x=0;x<w;++x){for(unsigned y=0;y<h;++y)a[y]=field[y*w+x];
  edt_line(a.data(),b.data(),unsigned(h));for(unsigned y=0;y<h;++y)result[y*w+x]=std::sqrt(double(b[y]));}return result;
}
inline double clearance_penalty(double d){return 3./((1.+d)*(1.+d));}
inline unsigned route_heading(std::uint32_t from,std::uint32_t to,std::size_t width){
 return to==from+1?0:from==to+1?1:to==from+width?2:3;
}
inline mtb::memory::CreativeBuffer<std::uint32_t> route(Stage& st,std::uint32_t start,std::uint32_t goal,const Eval& eval,double difficulty,bool informed=false,std::size_t* expanded=nullptr,const mtb::memory::CreativeBuffer<unsigned>* safety=nullptr,const mtb::memory::CreativeBuffer<double>* euclidean=nullptr,double turn_weight=0){
 const auto n=st.walkable.size();if(!st.width||!st.height||st.width>128||st.height>128||n!=st.width*st.height||st.floor.size()!=n||start>=n||goal>=n||st.clearance.size()!=n||(safety&&safety->size()!=n)||(euclidean&&euclidean->size()!=n)||(safety&&euclidean)||!st.clearance[start]||!st.clearance[goal]||!std::isfinite(turn_weight)||turn_weight<0||turn_weight>10)return {};
 const unsigned stride=turn_weight>0?5:1;const auto states=static_cast<std::uint32_t>(n*stride);
 const auto initial=start*stride+(stride==5?4:0);auto target=states;
 mtb::memory::CreativeBuffer<double> dist(states,std::numeric_limits<double>::infinity());mtb::memory::CreativeBuffer<std::uint32_t> prev(states,states);
 using Node=std::pair<double,std::uint32_t>;std::priority_queue<Node,mtb::memory::CreativeBuffer<Node>,std::greater<Node>> q;
 const auto heuristic=[&](std::uint32_t p){return informed?.99*(std::abs(int(p%st.width)-int(goal%st.width))+std::abs(int(p/st.width)-int(goal/st.width))):0.;};
 if(expanded)*expanded=0;dist[initial]=0;q.push({heuristic(start),initial});
 while(!q.empty()){const auto z=q.top();q.pop();const auto state=z.second,p=state/stride;
  if(z.first!=dist[state]+heuristic(p))continue;if(expanded)++*expanded;if(p==goal){target=state;break;}
  generators::neighbors(p,st.width,st.height,[&](auto v){
   if(!st.clearance[v])return;const double slope=std::abs(st.floor[p]-st.floor[v]);if(slope>.10)return;
   const unsigned dir=stride==5?route_heading(p,v,st.width):0;const auto next_state=v*stride+dir;
   const double corner=stride==5&&state%stride!=4&&state%stride!=dir?turn_weight:0.;
   const auto next=dist[state]+eval(Head::RouteCost,{std::clamp(10*slope,0.,1.),st.floor[v],difficulty})+(euclidean?clearance_penalty((*euclidean)[v]):safety?clearance_penalty((*safety)[v]):0.)+corner;
   if(next<dist[next_state]){dist[next_state]=next;prev[next_state]=state;q.push({next+heuristic(v),next_state});}
  });
 }
 if(target==states)return {};mtb::memory::CreativeBuffer<std::uint32_t> out;
 for(auto p=target;;p=prev[p]){if(p>=states||out.size()>=states)return {};out.push_back(p/stride);if(p==initial)break;}
 std::reverse(out.begin(),out.end());return out;
}
inline Stage stage(const Bank& bank,std::size_t w,std::size_t h,double difficulty,std::uint64_t seed,Mode mode=Mode::Native,bool quality=false){
 Stage st;if(w<32||h<32||w>128||h>128||!valid(difficulty)||!generators::valid_mode(mode))return st;
 st.width=w;st.height=h;const auto n=w*h;st.floor.resize(n);st.walkable.assign(n,0);st.prop.assign(n,0);
 Eval eval{bank,mode,st.evidence};const auto noise_seed=seed;
 for(std::size_t y=0;y<h;++y)for(std::size_t x=0;x<w;++x)
  st.floor[y*w+x]=static_cast<float>(std::clamp(eval(Head::Elevation,{x/double(w-1),quality?filtered_fbm(x/double(w-1),y/double(h-1),4,noise_seed,w,h):fbm(x/double(w-1),y/double(h-1),4,noise_seed),difficulty}),.44,.53));
 const auto carve=[&](int x,int y,int rx,int ry){
  for(int j=y-ry;j<=y+ry;++j)for(int i=x-rx;i<=x+rx;++i)
   if(i>0&&j>0&&i<int(w)-1&&j<int(h)-1)st.walkable[static_cast<std::size_t>(j)*w+i]=1;
 };
 for(unsigned r=0;r<2;++r)for(unsigned c=0;c<3;++c){
  int x=static_cast<int>((2*c+1)*w/6),y=static_cast<int>((2*r+1)*h/4);
  if(quality){const int jx=int(w/24),jy=int(h/18);x+=int(step(seed)%unsigned(2*jx+1))-jx;y+=int(step(seed)%unsigned(2*jy+1))-jy;}
  const int rx=static_cast<int>(w/12)+static_cast<int>(step(seed)%2),ry=static_cast<int>(h/10)+static_cast<int>(step(seed)%2);
  carve(x,y,rx,ry);st.rooms.push_back(static_cast<std::uint32_t>(y*w+x));
 }
 // Full two-by-three room graph with both horizontal and vertical links, hence loops.
 const auto join=[&](unsigned a,unsigned b){
  int x=st.rooms[a]%w,y=st.rooms[a]/w,tx=st.rooms[b]%w,ty=st.rooms[b]/w;
  while(x!=tx){carve(x,y,1,1);x+=x<tx?1:-1;}
  while(y!=ty){carve(x,y,1,1);y+=y<ty?1:-1;}carve(x,y,1,1);
 };
 if(!quality){for(unsigned r=0;r<2;++r){join(r*3,r*3+1);join(r*3+1,r*3+2);}for(unsigned c=0;c<3;++c)join(c,c+3);}
 else {
  // Minimum spanning tree of adjacent rooms plus one seeded non-tree edge.
  struct Link{unsigned a,b;double cost;};mtb::memory::CreativeBuffer<Link> links;
  constexpr std::array<unsigned,2> pairs[]={{0,1},{1,2},{3,4},{4,5},{0,3},{1,4},{2,5}};
  for(auto pair:pairs){const auto a=st.rooms[pair[0]],b=st.rooms[pair[1]];
   const auto length=std::abs(int(a%w)-int(b%w))+std::abs(int(a/w)-int(b/w));
   links.push_back({pair[0],pair[1],length*(.75+.5*random01(seed))});}
  std::stable_sort(links.begin(),links.end(),[](auto a,auto b){return a.cost<b.cost;});
  unsigned parent[6]={0,1,2,3,4,5};const auto root=[&](unsigned i){while(parent[i]!=i)i=parent[i];return i;};
  mtb::memory::CreativeBuffer<Link> spare;
  for(auto l:links){const auto a=root(l.a),b=root(l.b);if(a==b){spare.push_back(l);continue;}
   parent[a]=b;st.room_links.push_back({l.a,l.b});join(l.a,l.b);}
  if(spare.empty())return {};
  const auto l=spare[step(seed)%spare.size()];st.room_links.push_back({l.a,l.b});join(l.a,l.b);
 }
 st.spawn=st.rooms[0];st.objective=st.rooms[2];st.exit=st.rooms[5];
 if(!anchors_reachable(st))return {};
 // Place actual blocking props only if all room centers retain full 3x3 clearance
 // connectivity and no walkable floor tile becomes isolated from spawn.
 unsigned placed=0;const unsigned target=4+static_cast<unsigned>(difficulty*12);
 for(unsigned trial=0;trial<120&&placed<target;++trial){
  const auto p=static_cast<std::uint32_t>(step(seed)%n);if(!st.walkable[p]||std::find(st.rooms.begin(),st.rooms.end(),p)!=st.rooms.end())continue;
  // Bounded hard-core distance rejection: no clustering of placed props.
  if(quality){bool wellSeparated=true;const auto px=int(p%w),py=int(p/w);
   for(int dy=-3;dy<=3&&wellSeparated;++dy)for(int dx=-3;dx<=3;++dx){
    const int x=px+dx,y=py+dy;if(x>=0&&y>=0&&x<int(w)&&y<int(h)&&dx*dx+dy*dy<16&&st.prop[std::size_t(y)*w+x]){wellSeparated=false;break;}
   }if(!wellSeparated)continue;
  }
  st.walkable[p]=0;bool ok=anchors_reachable(st);
  if(ok){const auto seen=reachable(st,st.walkable,st.spawn);for(std::size_t i=0;i<n;++i)if(st.walkable[i]&&!seen[i]){ok=false;break;}}
  if(ok){st.prop[p]=1;++placed;}else{st.walkable[p]=1;anchors_reachable(st);}
 }
 const auto safe=quality?euclidean_obstacle_distance(st):mtb::memory::CreativeBuffer<double>{};const auto* safety=quality?&safe:nullptr;
 const double turn_weight=quality?.65:0.;
 st.route=route(st,st.spawn,st.exit,eval,difficulty,quality,nullptr,nullptr,safety,turn_weight);
 auto a=route(st,st.spawn,st.objective,eval,difficulty,quality,nullptr,nullptr,safety,turn_weight),b=route(st,st.objective,st.exit,eval,difficulty,quality,nullptr,nullptr,safety,turn_weight);
 if(st.route.empty()||a.empty()||b.empty())return {};st.via_objective=std::move(a);st.via_objective.insert(st.via_objective.end(),b.begin()+1,b.end());
 // Shared corner-indexed navigation triangles only on walkable tiles.
 st.nav_vertices.resize((w+1)*(h+1));
 proc::Buffer corners;
 bool gpu=proc::run(corners,FloorCorner,st.nav_vertices.size(),[&](std::size_t k,double* z){
  int x=int(k%(w+1)),y=int(k/(w+1)),count=0;
  for(int j=y-1;j<=y;++j)for(int i=x-1;i<=x;++i)
   if(i>=0&&j>=0&&i<int(w)&&j<int(h)&&st.walkable[j*w+i])z[count++]=st.floor[j*w+i];
  z[4]=count;
 });
 if(gpu)for(std::size_t k=0;k<st.nav_vertices.size();++k)
  st.nav_vertices[k]={float(k%(w+1)),float(corners[5*k]),float(k/(w+1))};
 else
 for(std::size_t y=0;y<=h;++y)for(std::size_t x=0;x<=w;++x){
  std::array<double,4> heights{};unsigned count=0;
  for(int j=-1;j<=0;++j)for(int i=-1;i<=0;++i){const auto xx=static_cast<int>(x)+i,yy=static_cast<int>(y)+j;
   if(xx>=0&&yy>=0&&xx<int(w)&&yy<int(h)&&st.walkable[static_cast<std::size_t>(yy)*w+xx]){heights[count++]=st.floor[static_cast<std::size_t>(yy)*w+xx];}}
  st.nav_vertices[y*(w+1)+x]={static_cast<float>(x),static_cast<float>(count?h30::sum(heights.data(),count)/count:.48),static_cast<float>(y)};
 }
 for(std::size_t y=0;y<h;++y)for(std::size_t x=0;x<w;++x)if(st.walkable[y*w+x]){
  const auto i=static_cast<std::uint32_t>(y*(w+1)+x),j=i+static_cast<std::uint32_t>(w+1);
  st.nav_indices.insert(st.nav_indices.end(),{i,j,i+1,i+1,j,j+1});
 }
 st.ok=true;return st;
}
enum class SoundKind : std::uint8_t {MetalHit,StoneHit,AirSweep,WindGust,MechanicalRumble};
// Bilinear 12 Hz high-pass with unity gain at Nyquist.
struct SubsonicFilter {
 double pole,prev=0,state=0;
 explicit SubsonicFilter(unsigned rate){
  const double a=std::tan(pi*12/rate);pole=(1-a)/(1+a);
 }
 double process(double x){
  state=pole*state+.5*(1+pole)*(x-prev);prev=x;return state;
 }
};
struct Sound{bool ok=false;unsigned rate=0;mtb::memory::CreativeBuffer<std::int16_t> stereo_pcm;Evidence evidence;};
inline Sound sound(const Bank& bank,SoundKind kind,unsigned rate,double seconds,double intensity,double pan,double distance,double occlusion,
    std::uint64_t seed,Mode mode=Mode::Native){
 Sound out;if(kind>SoundKind::MechanicalRumble||rate<8000||rate>48000||!std::isfinite(seconds)||seconds<.05||seconds>4||
  !valid(intensity)||!valid(pan)||!valid(distance)||!valid(occlusion)||!generators::valid_mode(mode))return out;
 const auto count=static_cast<std::size_t>(std::lround(rate*seconds));if(count<2||count>192000)return out;
 out.rate=rate;out.stereo_pcm.resize(count*2);Eval eval{bank,mode,out.evidence};
 const double variation=random01(seed);const auto family=(kind==SoundKind::AirSweep||kind==SoundKind::WindGust)?Head::Air:Head::Decay;
 const double shape=kind==SoundKind::MetalHit?.28:kind==SoundKind::StoneHit?.85:kind==SoundKind::MechanicalRumble?.08:.6;
 const auto curve=condition1(bank[static_cast<std::size_t>(family)],shape,variation);
 const double gain=std::clamp(eval(Head::Distance,{distance,occlusion,intensity}),0.,1.);
 mtb::memory::CreativeBuffer<double> mono(count);double low=0,high_base=0,occluded=0;
 const double cutoff=std::clamp(9000.*(1-.88*occlusion),100.,rate*.38);
 const double alpha=1-std::exp(-2*pi*cutoff/rate);
 const double slow=1-std::exp(-2*pi*240/rate),fast=1-std::exp(-2*pi*2200/rate);
 for(std::size_t i=0;i<count;++i){
  const double t=i/double(count-1),time=i/double(rate),noise=2*random01(seed)-1;
  low+=slow*(noise-low);high_base+=fast*(noise-high_base);double s=0;
  // Original inharmonic physical SFX, not music or copied recordings.
  if(kind==SoundKind::MetalHit||kind==SoundKind::StoneHit){
   const std::array<double,4> f=kind==SoundKind::MetalHit?std::array<double,4>{173,397,719,1337}:std::array<double,4>{54,119,231,476};
   for(unsigned k=0;k<4;++k){const double hz=f[k]*(.88+.24*variation);if(hz<rate*.44)s+=.23/(1+k)*std::sin(2*pi*hz*time)*std::exp(-(2.0+3.0*k)*time);}
   s+=.32*(kind==SoundKind::MetalHit?noise-high_base:low);
  }else if(kind==SoundKind::AirSweep)s=.72*(high_base-low)+.17*noise;
  else if(kind==SoundKind::WindGust)s=.8*low+.15*(high_base-low);
  else s=.6*low+.19*std::sin(2*pi*(42+17*variation)*time)+.09*std::sin(2*pi*(93+31*variation)*time);
  const auto env=eval.check(family,{t,shape,variation},mode==Mode::VerifiedStudent?curve.at(t):0.);
  occluded+=alpha*(s-occluded);mono[i]=occluded*std::clamp(env,0.,1.)*gain*intensity;
  if(!std::isfinite(mono[i]))return {};
 }
 // Equal-power stereo panning and bounded interaural time difference.
 const double left=std::sqrt(1-pan),right=std::sqrt(pan),ipd=(2*pan-1)*.00060*rate;
 const double dl=(std::max)(0.,ipd),dr=(std::max)(0.,-ipd);
 const auto echo=static_cast<std::size_t>(std::lround(.011*rate));
 const auto sample=[&](std::size_t i,double delay){
  const auto d=static_cast<std::size_t>(delay);
  if(i<d)return 0.;
  const auto j=i-d;
  // Four-point Lagrange interpolation preserves more treble at fractional ear delays.
  const double u=delay-d;
  if(u==0)return mono[j];
  if(j<2||j+1>=count)return mix(mono[j],j?mono[j-1]:0.,u);
  return -u*(1-u)*(2-u)*mono[j+1]/6+(1+u)*(1-u)*(2-u)*mono[j]/2
        +(1+u)*u*(2-u)*mono[j-1]/2-(1+u)*u*(1-u)*mono[j-2]/6;
 };
 proc::Buffer spatial;
 if(proc::run(spatial,SpatialPCM,count,[&](std::size_t i,double* z){
  const double t=i/double(count-1);
  z[0]=sample(i,dl);z[1]=sample(i,dr);z[2]=sample(i,echo);z[3]=left;z[4]=right;
  z[5]=(std::min)(1.,(std::min)(t/.02,(1-t)/.04));
 })){
  for(std::size_t i=0;i<count;++i)for(unsigned j=0;j<2;++j)
   out.stereo_pcm[2*i+j]=static_cast<std::int16_t>(spatial[6*i+j]);
  out.ok=true;return out;
 }
 for(std::size_t i=0;i<count;++i){
  const double t=i/double(count-1),fade=(std::min)(1.,(std::min)(t/.02,(1-t)/.04));
  const double l=fade*(left*sample(i,dl)+.10*right*sample(i,echo));
  const double r=fade*(right*sample(i,dr)+.10*left*sample(i,echo));
  out.stereo_pcm[2*i]=static_cast<std::int16_t>(std::lround(32767*std::clamp(l,-1.,1.)));
  out.stereo_pcm[2*i+1]=static_cast<std::int16_t>(std::lround(32767*std::clamp(r,-1.,1.)));
 }
 out.ok=true;return out;
}
enum class ShapeKind : std::uint8_t {RoundedBlock,Rock,Lathe};
struct MeshLod{
 mtb::memory::CreativeBuffer<std::array<float,3>> vertices,normals;
 mtb::memory::CreativeBuffer<std::uint32_t> indices;
 mtb::memory::CreativeBuffer<std::array<float,2>> corner_uv;
 mtb::memory::CreativeBuffer<std::array<float,4>> corner_tangent;
};
struct Mesh{bool ok=false;std::array<MeshLod,3> lod;Evidence evidence;};
// Fixed surface differentials for stable normals across nested LODs.
template<class Position> inline V3 differential_normal(V3 p,Position& position){
 const V3 a=normal(cross(std::abs(p[1])<.9?V3{0,1,0}:V3{1,0,0},p)),b=cross(p,a);
 constexpr double h=1e-4;
 const auto eval=[&](V3 q){q=normal(q);return position(q[0],q[1],q[2]);};
 const auto tangent=[&](V3 dir){
  const auto delta=[&](double step){return sub(eval(add(p,mul(dir,step))),eval(sub(p,mul(dir,step))));};
  return mul(sub(mul(delta(h),8.),delta(2*h)),1./6.);
 };
 const auto u=tangent(a),v=tangent(b);
 const auto n=cross(u,v);return dot(n,n)>1e-24&&dot(n,p)>0?normal(n):V3{};
}
inline double triangle_quality(V3 a,V3 b,V3 c){
 // HM2.0: equal quality under uniform changes of asset units.
 V3 u=sub(b,a),v=sub(c,a),w=sub(c,b);
 double peak=0.;
 for(unsigned i=0;i<3;++i){
  if(!std::isfinite(a[i])||!std::isfinite(b[i])||!std::isfinite(c[i]))return 0.;
  peak=(std::max)({peak,std::abs(u[i]),std::abs(v[i]),std::abs(w[i])});
 }
 if(!std::isfinite(peak)){
  // Subtraction of opposing finite coordinates overflowed.
  return triangle_quality(mul(a,.25),mul(b,.25),mul(c,.25));
 }
 if(peak==0.)return 0.;
 if(peak<1e-5||peak>1e60){
  for(auto edge:{&u,&v,&w})for(auto& x:*edge)x/=peak;
 }
 const auto n=cross(u,v);
 const double den=dot(u,u)+dot(v,v)+dot(w,w);
 return std::clamp(2*std::sqrt(3.)*std::hypot(n[0],n[1],n[2])/den,0.,1.);
}
inline bool prefer_other_diagonal(V3 a,V3 b,V3 c,V3 d){
 const double old=(std::min)(triangle_quality(a,c,b),triangle_quality(b,c,d));
 const double next=(std::min)(triangle_quality(a,c,d),triangle_quality(a,d,b));
 return next>old+1e-12;
}
inline double quality_polar_angle(double u){
 u=std::clamp(u,0.,1.);return .5*pi*u+std::atan2(std::sqrt(u),std::sqrt(1-u));
}
template<class Position>
inline MeshLod mesh_lod_parametric(unsigned rings,unsigned segments,Position position,bool quality=false,bool adaptive_diagonal=false,bool area_sampling=false,bool radial_profile=false){
 MeshLod out;mtb::memory::CreativeBuffer<std::array<float,2>> uv;mtb::memory::CreativeBuffer<V3> directions;
 const auto vertex=[&](double x,double y,double z,double u,double v){
  const auto p=position(x,y,z);
  out.vertices.push_back({static_cast<float>(p[0]),static_cast<float>(p[1]),static_cast<float>(p[2])});
  uv.push_back({static_cast<float>(u),static_cast<float>(v)});if(quality)directions.push_back({x,y,z});
 };
 vertex(0,1,0,0,0);
 mtb::memory::CreativeBuffer<std::array<double,2>> azimuth(segments);
 for(unsigned j=0;j<segments;++j){const double theta=2*pi*j/segments;azimuth[j]={std::cos(theta),std::sin(theta)};}
 for(unsigned i=1;i<rings;++i){const double v=i/double(rings),phi=quality&&area_sampling?quality_polar_angle(v):pi*i/rings;
  const double sp=std::sin(phi),cp=std::cos(phi),uv_y=quality&&area_sampling?phi/pi:i/double(rings);
  for(unsigned j=0;j<segments;++j)
   vertex(sp*azimuth[j][0],cp,sp*azimuth[j][1],j/double(segments),uv_y);}
 vertex(0,-1,0,0,1);
 const auto south=static_cast<std::uint32_t>(out.vertices.size()-1);
 const auto index=[&](unsigned row,unsigned col){return static_cast<std::uint32_t>(1+row*segments+col%segments);};
 const auto as_v=[&](std::uint32_t i){const auto& p=out.vertices[i];return V3{p[0],p[1],p[2]};};
 const auto tri=[&](std::uint32_t a,std::uint32_t b,std::uint32_t c){
  // Positive radial cross-sections have fixed winding even at concave necks.
  if(radial_profile||dot(cross(sub(as_v(b),as_v(a)),sub(as_v(c),as_v(a))),as_v(a))<0)std::swap(b,c);
  out.indices.insert(out.indices.end(),{a,b,c});
  const std::array<std::uint32_t,3> ids{a,b,c};std::array<std::array<float,2>,3> t{uv[a],uv[b],uv[c]};
  float lo=1,hi=0;for(unsigned i=0;i<3;++i)if(ids[i]!=0&&ids[i]!=south){lo=(std::min)(lo,t[i][0]);hi=(std::max)(hi,t[i][0]);}
  if(hi-lo>.5f)for(unsigned i=0;i<3;++i)if(ids[i]!=0&&ids[i]!=south&&t[i][0]<.5f)t[i][0]+=1;
  for(unsigned i=0;i<3;++i)if(ids[i]==0||ids[i]==south)t[i][0]=.5f*(t[(i+1)%3][0]+t[(i+2)%3][0]);
  for(auto q:t)out.corner_uv.push_back(q);
 };
 for(unsigned j=0;j<segments;++j)tri(0,index(0,j),index(0,j+1));
 for(unsigned i=0;i+1<rings-1;++i)for(unsigned j=0;j<segments;++j){
  const auto a=index(i,j),b=index(i,j+1),c=index(i+1,j),d=index(i+1,j+1);
  if(quality&&adaptive_diagonal&&prefer_other_diagonal(as_v(a),as_v(b),as_v(c),as_v(d))){tri(a,c,d);tri(a,d,b);}
  else{tri(a,c,b);tri(b,c,d);}}
 for(unsigned j=0;j<segments;++j)tri(south,index(rings-2,j+1),index(rings-2,j));
 mtb::memory::CreativeBuffer<V3> accum(out.vertices.size());
 proc::Buffer faces;
 bool gpu=proc::run(faces,Face,out.indices.size()/3,[&](std::size_t k,double* z){
  auto a=as_v(out.indices[3*k]);
  for(int j=0;j<2;++j){
   auto edge=sub(as_v(out.indices[3*k+j+1]),a);
   std::copy_n(edge.begin(),3,z+3*j);
  }
 });
 for(std::size_t i=0;i<out.indices.size();i+=3){
  const auto a=out.indices[i],b=out.indices[i+1],c=out.indices[i+2];const auto n=gpu?V3{faces[2*i],faces[2*i+1],faces[2*i+2]}:cross(sub(as_v(b),as_v(a)),sub(as_v(c),as_v(a)));
  if(dot(n,n)<1e-20||(!radial_profile&&dot(n,as_v(a))<=0))return {};
  if(!quality){for(auto p:{a,b,c})accum[p]=add(accum[p],n);}
  else{ // Inverse squared edge-length weighting of oriented face cross products.
   const std::array<std::uint32_t,3> ids{a,b,c};
   for(unsigned j=0;j<3;++j){const auto u=sub(as_v(ids[(j+1)%3]),as_v(ids[j])),v=sub(as_v(ids[(j+2)%3]),as_v(ids[j]));
    const auto d=dot(u,u)*dot(v,v);if(d>1e-24)accum[ids[j]]=add(accum[ids[j]],mul(n,1/d));}
  }
 }
 for(unsigned i=0;i<accum.size();++i){auto n=h30::normal3(accum[i]);if(quality){auto d=differential_normal(directions[i],position);if(dot(d,d)>.5)n=h30::normal3(d);}out.normals.push_back({static_cast<float>(n[0]),static_cast<float>(n[1]),static_cast<float>(n[2])});}
 // Per-corner UV derivatives and tangent frame. Seam coordinates remain split.
 for(std::size_t i=0;i<out.indices.size();i+=3){
  const auto e1=sub(as_v(out.indices[i+1]),as_v(out.indices[i])),e2=sub(as_v(out.indices[i+2]),as_v(out.indices[i]));
  const auto p=out.corner_uv[i],q=out.corner_uv[i+1],r=out.corner_uv[i+2];
  const double u1=q[0]-p[0],v1=q[1]-p[1],u2=r[0]-p[0],v2=r[1]-p[1],det=u1*v2-u2*v1;
  if(std::abs(det)<1e-12)return {};
  const auto tangent=mul(sub(mul(e1,v2),mul(e2,v1)),1/det),bitangent=mul(sub(mul(e2,u1),mul(e1,u2)),1/det);
  for(unsigned j=0;j<3;++j){const auto& n0=out.normals[out.indices[i+j]];const V3 n{n0[0],n0[1],n0[2]};
   auto t=sub(tangent,mul(n,dot(n,tangent)));if(dot(t,t)<1e-12)t=cross(n,std::abs(n[1])<.9?V3{0,1,0}:V3{1,0,0});
   t=normal(t);const float sign=dot(cross(n,t),bitangent)<0?-1.f:1.f;
   out.corner_tangent.push_back({static_cast<float>(t[0]),static_cast<float>(t[1]),static_cast<float>(t[2]),sign});
  }
 }
 if(quality){
  mtb::memory::CreativeBuffer<std::array<V3,4>> tangent_sum(out.vertices.size());
  const auto group=[&](std::size_t j){return unsigned(out.corner_uv[j][0]>=1.f)*2+unsigned(out.corner_tangent[j][3]<0);};
  for(std::size_t j=0;j<out.indices.size();++j){const auto i=out.indices[j];if(i==0||i==south)continue;
   const auto t=out.corner_tangent[j];const auto b=j-j%3;
   const auto u=sub(as_v(out.indices[b+(j+1)%3]),as_v(i)),v=sub(as_v(out.indices[b+(j+2)%3]),as_v(i));
   const auto axis=cross(u,v);
   const double angle=std::atan2(std::hypot(axis[0],axis[1],axis[2]),dot(u,v));
   auto& a=tangent_sum[i][group(j)];a=add(a,mul({t[0],t[1],t[2]},angle));}
  for(std::size_t j=0;j<out.indices.size();++j){const auto i=out.indices[j];if(i==0||i==south)continue;
   const auto n0=out.normals[i];const V3 n{n0[0],n0[1],n0[2]};auto t=tangent_sum[i][group(j)];
   t=sub(t,mul(n,dot(t,n)));if(dot(t,t)>1e-12){t=normal(t);for(unsigned k=0;k<3;++k)out.corner_tangent[j][k]=float(t[k]);}
  }
 }
 return out;
}
inline MeshLod mesh_lod(const Eval& eval,ShapeKind kind,unsigned rings,unsigned segments,double style,double phase,bool quality=false){
 return mesh_lod_parametric(rings,segments,[&](double x,double y,double z)->V3{
  const bool lathe=quality&&kind==ShapeKind::Lathe;
  const double dominant=lathe?std::abs(y):(std::max)({std::abs(x),std::abs(y),std::abs(z)});
  const double noise=lathe?.5+.5*std::sin(4.1*y+phase)*std::cos(2.8*y+phase):.5+.5*std::sin(3.7*x+4.1*y+phase)*std::cos(4.3*z-2.8*y-phase);
  double radius=eval(Head::Radius,{dominant,style,.5+.5*y});
  const auto detail=eval(Head::Detail,{noise,style,lathe?.5+.5*y:.5+.5*z});
  double sy=1,scale=1;
  if(kind==ShapeKind::RoundedBlock){
   const double p=2.5+5.5*style;scale=std::pow(std::pow(std::abs(x),p)+std::pow(std::abs(y),p)+std::pow(std::abs(z),p),-1/p);
   radius*=scale;radius+=.25*detail;
  }else if(kind==ShapeKind::Rock){radius+=1.8*detail+.10*std::sin(4*x+5*z+phase)*std::cos(3*y+phase)*style;sy=.85;}
  else{radius*=.68+.27*std::exp(-6*(y+.18)*(y+.18));radius+=.35*detail;sy=1.42;}
  radius=std::clamp(radius,.35,1.6);
  return {x*radius,y*radius*sy,z*radius};
 },quality,quality,quality);
}
inline Mesh mesh(const Bank& bank,ShapeKind kind,unsigned rings,unsigned segments,double style,std::uint64_t seed,Mode mode=Mode::Native,bool quality=false){
 Mesh out;if(kind>ShapeKind::Lathe||rings<24||rings>96||segments<32||segments>128||rings%4||segments%4||!valid(style)||!generators::valid_mode(mode))return out;
 Eval eval{bank,mode,out.evidence};const double phase=2*pi*random01(seed);
 for(unsigned l=0;l<3;++l){out.lod[l]=mesh_lod(eval,kind,rings>>l,segments>>l,style,phase,quality);if(out.lod[l].indices.empty())return {};}
 out.ok=true;return out;
}
} // namespace mtb::ai::creative
