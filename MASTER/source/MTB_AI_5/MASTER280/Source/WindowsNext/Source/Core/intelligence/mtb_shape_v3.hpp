// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Original bounded silhouette specialist. Not a TRELLIS inference implementation.
#pragma once
#include "mtb_creative_assets.hpp"
#include "mtb_shape_v3_weights.hpp"

namespace mtb::ai::creative::shape_v3 {
using Coeff=std::array<double,4>;
using Profile=std::array<double,16>;
inline constexpr Coeff lower{.38,-.085,-.065,-.035},upper{.66,.085,.065,.035};
inline constexpr std::size_t payload_bytes=sizeof(coefficients)+sizeof(scales);
static_assert(payload_bytes==304,"shape V3 payload");
struct Fit {
 bool ok=false,student_used=false;
 Coeff latent{};
 double native_residual=0,selected_residual=0,full_mask_residual=0;
};
struct Asset {Mesh mesh;Fit fit;};
inline Coeff basis(double t){
 const double s=std::sqrt((std::max)(0.,1-t*t));
 return {s,s*t,s*(2*t*t-1),s*(4*t*t*t-3*t)};
}
inline double product(const Coeff& a,const Coeff& b){
 double v=0;for(unsigned k=0;k<4;++k)v+=a[k]*b[k];return v;
}
inline Coeff bound(Coeff c){
 for(unsigned i=0;i<4;++i)c[i]=std::clamp(c[i],lower[i],upper[i]);return c;
}
inline double ordinate(unsigned i){return 1-2*(i+.5)/16.;}
inline double residual(const Profile& p,const Coeff& c){
 double err=0;for(unsigned i=0;i<16;++i){const double d=product(basis(ordinate(i)),c)-p[i];err+=d*d;}return std::sqrt(err/16);
}
// Fixed-size normal equations. For this fixed, well-conditioned basis pivoting
// is sufficient; double precision, no per-fit dynamic allocation.
inline Coeff native_fit(const Profile& p){
 double m[4][5]{};
 for(unsigned i=0;i<16;++i){const auto a=basis(ordinate(i));
  for(unsigned j=0;j<4;++j){for(unsigned k=0;k<4;++k)m[j][k]+=a[j]*a[k];m[j][4]+=a[j]*p[i];}}
 for(unsigned j=0;j<4;++j){
  unsigned pivot=j;for(unsigned k=j+1;k<4;++k)if(std::abs(m[k][j])>std::abs(m[pivot][j]))pivot=k;
  for(unsigned k=j;k<5;++k)std::swap(m[j][k],m[pivot][k]);
  const double q=m[j][j];if(!std::isfinite(q)||std::abs(q)<1e-12)return {.52,0,0,0};
  for(unsigned k=j;k<5;++k)m[j][k]/=q;
  for(unsigned i=0;i<4;++i)if(i!=j){const double f=m[i][j];for(unsigned k=j;k<5;++k)m[i][k]-=f*m[j][k];}
 }
 return bound({m[0][4],m[1][4],m[2][4],m[3][4]});
}
inline Coeff student_fit(const Profile& p,const decltype(scales)& ws=scales,const decltype(coefficients)& wq=coefficients,bool offload=false){
 std::array<double,17> x{};x[0]=1;
 std::copy(p.begin(),p.end(),x.begin()+1);
 return bound(dispatch::rows<4>(x,ws,wq,0,offload));
}
inline Fit fit_profile(const Profile& p,Mode mode,const decltype(scales)& ws=scales,const decltype(coefficients)& wq=coefficients){
 Fit f;if(!generators::valid_mode(mode))return f;
 for(double x:p)if(!std::isfinite(x)||x<=0||x>=.92)return f;
 auto n=native_fit(p);f.native_residual=residual(p,n);
 if(f.native_residual>.045)return f;
 f.latent=n;f.selected_residual=f.native_residual;
 // Native inversion is superior when the silhouette is clean.
 if(mode==Mode::VerifiedStudent&&f.native_residual>=.006){
  const auto s=student_fit(p,ws,wq,true);const double e=residual(p,s);
  double delta=0;for(unsigned i=0;i<4;++i)delta=(std::max)(delta,std::abs(n[i]-s[i]));
  if(e<=.045&&e<=f.native_residual+.008&&delta<=.06){
   // Limit extra profile error to half a normalized 8-bit step.
   for(double t:{1.,.5,.25,.125,.0625}){
    Coeff candidate=s;
    if(t!=1.)for(unsigned k=0;k<4;++k)candidate[k]=std::fma(t,s[k]-n[k],n[k]);
    const double rms=t==1.?e:residual(p,candidate);
    if(rms<=f.native_residual||control_error(rms,f.native_residual)<=.5/255.){
     f.latent=candidate;f.selected_residual=rms;f.student_used=true;break;
    }
   }
  }
 }
 f.ok=true;return f;
}
// Full observed rows with bounded influence. Student/native sparse fit is
// the starting prior; reject a refinement that worsens observed RMS.
inline Coeff refine_rows(const std::array<double,256>& rows,unsigned size,Coeff c){
 for(unsigned iteration=0;iteration<5;++iteration){
  double m[4][5]{};
  for(unsigned y=0;y<size;++y){
   const auto a=basis(1-2*(y+.5)/size);const double e=std::abs(product(a,c)-rows[y]);
   const double w=e<=.012?1.:.012/e;
   for(unsigned j=0;j<4;++j){for(unsigned k=0;k<4;++k)m[j][k]+=w*a[j]*a[k];m[j][4]+=w*a[j]*rows[y];}
  }
  for(unsigned j=0;j<4;++j){unsigned k=j;for(unsigned i=j+1;i<4;++i)if(std::abs(m[i][j])>std::abs(m[k][j]))k=i;
   for(unsigned i=j;i<5;++i)std::swap(m[j][i],m[k][i]);const auto q=m[j][j];if(!std::isfinite(q)||std::abs(q)<1e-12)return c;
   for(unsigned i=j;i<5;++i)m[j][i]/=q;
   for(unsigned i=0;i<4;++i)if(i!=j){const auto a=m[i][j];for(unsigned l=j;l<5;++l)m[i][l]-=a*m[j][l];}
  }c=bound({m[0][4],m[1][4],m[2][4],m[3][4]});
 }return c;
}
// Solve the box-constrained quadratic rather than clipping the unconstrained
// solution componentwise. Exact per-coordinate minimizers yield monotonic SSE.
inline Coeff refine_box(const std::array<double,256>& rows,unsigned size,Coeff c,const std::array<double,256>* weight=nullptr){
 if(size==0||size>rows.size())return c;
 double gram[4][4]{},rhs[4]{};
 for(unsigned y=0;y<size;++y){const auto a=basis(1-2*(y+.5)/size);
  for(unsigned j=0;j<4;++j){const double w=weight?(*weight)[y]:1.;rhs[j]+=w*a[j]*rows[y];for(unsigned k=0;k<4;++k)gram[j][k]+=w*a[j]*a[k];}}
 c=bound(c);
 for(unsigned sweep=0;sweep<64;++sweep){double delta=0;
  for(unsigned j=0;j<4;++j){if(gram[j][j]<=1e-12)return c;
   double z=rhs[j];for(unsigned k=0;k<4;++k)if(k!=j)z-=gram[j][k]*c[k];
   const double x=std::clamp(z/gram[j][j],lower[j],upper[j]);delta=(std::max)(delta,std::abs(x-c[j]));c[j]=x;}
  if(delta<1e-13)break;
 }return c;
}
// Enumerate the 3^4 active-set patterns of this tiny convex box QP.
// Each free subproblem is solved by pivoted elimination; feasible candidates
// compete by weighted residual SSE. No iterative tolerance dependence.
inline Coeff refine_active_box(const std::array<double,256>& rows,unsigned size,Coeff start,const std::array<double,256>* weights=nullptr){
 if(!size||size>rows.size())return start;
 double g[4][4]{},rhs[4]{};
 for(unsigned y=0;y<size;++y){const auto a=basis(1-2*(y+.5)/size);const double w=weights?(*weights)[y]:1.;
  if(!std::isfinite(rows[y])||!std::isfinite(w)||w<0)return start;
  for(unsigned j=0;j<4;++j){rhs[j]+=w*a[j]*rows[y];for(unsigned k=0;k<4;++k)g[j][k]+=w*a[j]*a[k];}}
 const auto objective=[&](const Coeff& x){double v=0;for(unsigned j=0;j<4;++j){v-=2*x[j]*rhs[j];for(unsigned k=0;k<4;++k)v+=x[j]*g[j][k]*x[k];}return v;};
 auto best=bound(start);double value=objective(best);
 for(unsigned state=0;state<81;++state){unsigned code=state,count=0;std::array<unsigned,4> free{};Coeff c{};std::array<bool,4> is_free{};
  for(unsigned j=0;j<4;++j){const unsigned s=code%3;code/=3;if(s==0){free[count++]=j;is_free[j]=true;}else c[j]=s==1?lower[j]:upper[j];}
  double a[4][5]{};for(unsigned j=0;j<count;++j){const auto z=free[j];a[j][count]=rhs[z];for(unsigned k=0;k<4;++k)if(!is_free[k])a[j][count]-=g[z][k]*c[k];for(unsigned k=0;k<count;++k)a[j][k]=g[z][free[k]];}
  bool ok=true;for(unsigned j=0;j<count;++j){unsigned p=j;for(unsigned k=j+1;k<count;++k)if(std::abs(a[k][j])>std::abs(a[p][j]))p=k;
   if(std::abs(a[p][j])<1e-13){ok=false;break;}for(unsigned k=j;k<=count;++k)std::swap(a[j][k],a[p][k]);
   const double d=a[j][j];for(unsigned k=j;k<=count;++k)a[j][k]/=d;
   for(unsigned k=0;k<count;++k)if(k!=j){const double q=a[k][j];for(unsigned l=j;l<=count;++l)a[k][l]-=q*a[j][l];}}
  if(!ok)continue;for(unsigned j=0;j<count;++j){const auto k=free[j];const double x=a[j][count];if(x<lower[k]-1e-12||x>upper[k]+1e-12||!std::isfinite(x)){ok=false;break;}c[k]=std::clamp(x,lower[k],upper[k]);}
  if(ok){const double v=objective(c);if(v<value){best=c;value=v;}}
 }
 return best;
}
// Sparse-contamination IRLS on the same four bounded coefficients. Do not
// use robust fitting just because a clean shape has small raster noise.
inline Coeff refine_outliers(const std::array<double,256>& rows,unsigned size,Coeff start,bool redescend=true){
 if(size<16||size>rows.size())return start;
 std::array<double,256> e{},sorted{},w{};unsigned spikes=0;
 for(unsigned y=0;y<size;++y)e[y]=std::abs(product(basis(1-2*(y+.5)/size),start)-rows[y]);
 sorted=e;std::sort(sorted.begin(),sorted.begin()+size);
 const double cutoff=(std::max)(.012,4.5*sorted[size/2]);
 for(unsigned y=0;y<size;++y)spikes+=e[y]>cutoff;
 if(!spikes||spikes*6>size)return start;
 auto c=start;
 for(unsigned it=0;it<5;++it){for(unsigned y=0;y<size;++y){
  const double r=std::abs(product(basis(1-2*(y+.5)/size),c)-rows[y]);
  w[y]=r<=cutoff?1.:cutoff/r;
 }c=refine_active_box(rows,size,c,&w);}
 const auto loss=[&](Coeff x){double v=0;for(unsigned y=0;y<size;++y){
  const double r=std::abs(product(basis(1-2*(y+.5)/size),x)-rows[y]);
  v+=r<=cutoff?.5*r*r:cutoff*(r-.5*cutoff);
 }return v;};
 if(loss(c)>loss(start))c=start;
 if(!redescend)return c;
 // Tukey bounded influence after Huber initialization, only on sparse spikes.
 // Retain the Huber fit if support collapses or bounded robust loss grows.
 const auto robust_loss=[&](Coeff x){double sum=0;for(unsigned y=0;y<size;++y){
  const double u=std::abs(product(basis(1-2*(y+.5)/size),x)-rows[y])/cutoff;
  const double a=(std::max)(0.,1-u*u);sum+=1-a*a*a;}return sum;};
 for(unsigned it=0;it<4;++it){unsigned support=0;for(unsigned y=0;y<size;++y){
  const double u=std::abs(product(basis(1-2*(y+.5)/size),c)-rows[y])/cutoff;
  const double a=(std::max)(0.,1-u*u);w[y]=a*a;support+=w[y]>.05;}
  if(support*6<size*5)break;const auto next=refine_active_box(rows,size,c,&w);
  if(robust_loss(next)>robust_loss(c)+1e-12)break;c=next;
 }return c;
}
// A single centered, front-facing, vertically framed, soft alpha silhouette.
// This is not a general foreground segmenter. Unknown depth is assumed rotational.
inline Fit fit_mask(const std::vector<std::uint8_t>& alpha,unsigned size,Mode mode,const decltype(scales)& ws=scales,const decltype(coefficients)& wq=coefficients){
 if((size!=64&&size!=128&&size!=256)||alpha.size()!=std::size_t(size)*size||!generators::valid_mode(mode))return {};
 std::array<double,256> rows{};
 for(unsigned y=0;y<size;++y){
  double total=0,centroid=0;unsigned runs=0;bool active=false;
  for(unsigned x=0;x<size;++x){
   const double a=alpha[std::size_t(y)*size+x]/255.;
   if((x==0||x+1==size)&&a>.05)return {};
   if(a>.5&&!active)++runs;active=a>.5;
   total+=a;centroid+=a*(2*(x+.5)/size-1);
  }
  if(total<1||runs!=1||std::abs(centroid/total)>.07||total/size>=.92)return {};
  rows[y]=total/size;
 }
 Profile p{};
 for(unsigned i=0;i<16;++i){
  const double row=(i+.5)*size/16.-.5;
  const auto j=static_cast<unsigned>(row);p[i]=mix(rows[j],rows[j+1],row-j);
 }
 auto f=fit_profile(p,mode,ws,wq);if(!f.ok)return {};
 const auto check=[&](const Coeff& c){
  double sq=0,max_error=0;for(unsigned y=0;y<size;++y){
   const double t=1-2*(y+.5)/size,d=rows[y]-product(basis(t),c);
   sq+=d*d;max_error=(std::max)(max_error,std::abs(d));}
  return std::array<double,2>{std::sqrt(sq/size),max_error};
 };
 auto error=check(f.latent);
 // Validate against ALL observed rows, not just the 16 learned features.
 if(f.student_used&&(error[0]>.035||error[1]>.075)){
  f=fit_profile(p,Mode::Native,ws,wq);if(!f.ok)return {};error=check(f.latent);
 }
 const auto candidate=refine_rows(rows,size,f.latent);const auto next=check(candidate);
 if(next[0]<=error[0]&&next[1]<=.075){f.latent=candidate;error=next;f.selected_residual=residual(p,candidate);}
 const auto box=refine_active_box(rows,size,f.latent);const auto bounded=check(box);
 if(bounded[0]<=error[0]&&bounded[1]<=.075){f.latent=box;error=bounded;f.selected_residual=residual(p,box);}
 const auto robust=refine_outliers(rows,size,f.latent);const auto robust_error=check(robust);
 // A small observed SSE tradeoff is allowed only for sparse robust residuals;
 // the original absolute full-row rejection gates are unchanged.
 if(robust!=f.latent&&robust_error[0]<=error[0]+.0015&&robust_error[1]<=.075){f.latent=robust;error=robust_error;f.selected_residual=residual(p,robust);}
 if(error[0]>.035||error[1]>.075)return {};
 f.full_mask_residual=error[0];return f;
}
inline Asset generate(const std::vector<std::uint8_t>& alpha,unsigned size,unsigned rings,unsigned segments,Mode mode,const decltype(scales)& ws=scales,const decltype(coefficients)& wq=coefficients){
 if(rings<24||rings>96||segments<32||segments>128||rings%4||segments%4)return {};
 Asset out;out.fit=fit_mask(alpha,size,mode,ws,wq);if(!out.fit.ok)return {};
 const auto& c=out.fit.latent;
 for(unsigned k=0;k<3;++k){
  out.mesh.lod[k]=mesh_lod_parametric(rings>>k,segments>>k,[&](double x,double y,double z)->V3{
   const double r=c[0]+c[1]*y+c[2]*(2*y*y-1)+c[3]*(4*y*y*y-3*y);
   return {x*r,y,z*r};
  },true);
  if(out.mesh.lod[k].indices.empty())return {};
 }
 // Separate fitted-model evidence; do not imply access to real-world 3D truth
 // through Creative V2's native-reference evidence counters.
 out.mesh.ok=true;return out;
}
// Two centered, aligned orthogonal alpha silhouettes. The same fitted bank
// reconstructs the two observed radial profiles; unseen cross sections are
// assumed elliptical (not arbitrary visual-hull/photogrammetry reconstruction).
struct OrthogonalAsset{Mesh mesh;Fit front,side;};
inline OrthogonalAsset generate_orthogonal(const std::vector<std::uint8_t>& front,const std::vector<std::uint8_t>& side,
 unsigned size,unsigned rings,unsigned segments,Mode mode,const decltype(scales)& ws=scales,const decltype(coefficients)& wq=coefficients){
 if(rings<24||rings>96||segments<32||segments>128||rings%4||segments%4)return {};
 OrthogonalAsset out;out.front=fit_mask(front,size,mode,ws,wq);out.side=fit_mask(side,size,mode,ws,wq);
 if(!out.front.ok||!out.side.ok)return {};
 for(unsigned k=0;k<3;++k){
  out.mesh.lod[k]=mesh_lod_parametric(rings>>k,segments>>k,[&](double x,double y,double z)->V3{
   const auto radius=[&](const Coeff& c){return c[0]+c[1]*y+c[2]*(2*y*y-1)+c[3]*(4*y*y*y-3*y);};
   return {x*radius(out.front.latent),y,z*radius(out.side.latent)};
  },true);if(out.mesh.lod[k].indices.empty())return {};
 }out.mesh.ok=true;return out;
}

}
