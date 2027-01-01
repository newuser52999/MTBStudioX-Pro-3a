// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Rigid dual-quaternion preview of the existing generated rest surface.
// Independent implementation; no external skinning code or model assets.
#pragma once
#include "../mtb_shared_pool.hpp"
#include "mtb_character_surface.hpp"
namespace mtb::ai::creative::character_v1 {
namespace pose_detail {
using Q=std::array<double,4>; // scalar last
inline Q qconj(Q a){return {-a[0],-a[1],-a[2],a[3]};}
inline double qdot(Q a,Q b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]+a[3]*b[3];}
inline Q qmul(Q a,Q b){const V3 x{a[0],a[1],a[2]},y{b[0],b[1],b[2]};
 const auto v=add(add(mul(y,a[3]),mul(x,b[3])),cross(x,y));return {v[0],v[1],v[2],a[3]*b[3]-dot(x,y)};}
inline Q qscale(Q a,double s){for(auto& v:a)v*=s;return a;}
inline Q qadd(Q a,Q b){for(unsigned k=0;k<4;++k)a[k]+=b[k];return a;}
inline V3 rotate(Q q,V3 p){auto r=qmul(qmul(q,{p[0],p[1],p[2],0}),qconj(q));return {r[0],r[1],r[2]};}
struct DQ{Q real{0,0,0,1},dual{};};
inline DQ rigid(Q q,V3 t){return {q,qscale(qmul({t[0],t[1],t[2],0},q),.5)};}
inline DQ blend(const std::array<DQ,4>& d,const std::array<SkinInfluence,4>& w){
 Q r{},v{};unsigned anchor=0;for(unsigned j=1;j<4;++j)if(w[j].weight>w[anchor].weight)anchor=j;
 for(unsigned j=0;j<4;++j){const double k=(qdot(d[anchor].real,d[j].real)<0?-1.:1.)*w[j].weight;
  r=qadd(r,qscale(d[j].real,k));v=qadd(v,qscale(d[j].dual,k));}
 const double n=std::sqrt(qdot(r,r));if(!(n>1e-12)||!std::isfinite(n))return {};
 r=qscale(r,1/n);v=qscale(v,1/n);v=qadd(v,qscale(r,-qdot(r,v)));return {r,v};
}
inline V3 transform(const DQ& d,V3 p){const auto t=qscale(qmul(d.dual,qconj(d.real)),2);return add(rotate(d.real,p),{t[0],t[1],t[2]});}
}
struct PosePreview{bool ok=false;MeshLod geometry;};
inline bool posed_normals(MeshLod& g,const MeshLod& rest,bool preserve_rigid=false){
 if(g.vertices.size()!=rest.vertices.size()||g.normals.size()!=g.vertices.size()||g.indices.size()%3)return false;
 if(g.vertices==rest.vertices)return true;
 mtb::memory::CreativeBuffer<V3> sum(g.vertices.size());mtb::memory::CreativeBuffer<unsigned char> changed(g.vertices.size());
 const auto vertex=[&](unsigned i){const auto p=g.vertices[i];return V3{p[0],p[1],p[2]};};
 for(std::size_t i=0;i<g.indices.size();i+=3){
  std::array<unsigned,3> id{g.indices[i],g.indices[i+1],g.indices[i+2]};
  for(auto a:id)if(a>=g.vertices.size())return false;
  const auto e=cross(sub(vertex(id[1]),vertex(id[0])),sub(vertex(id[2]),vertex(id[0])));
  const auto length=std::sqrt(dot(e,e));if(!(length>1e-12))continue;
  const auto face=mul(e,1/length);bool moved=false;for(auto a:id)moved|=g.vertices[a]!=rest.vertices[a];
  if(preserve_rigid&&moved){
   bool strained=false;
   for(unsigned j=0;j<3;++j){const auto a=id[j],b=id[(j+1)%3];
    const auto x=rest.vertices[a],y=rest.vertices[b];const auto before=sub({x[0],x[1],x[2]},{y[0],y[1],y[2]}),after=sub(vertex(a),vertex(b));
    const double old=dot(before,before),now=dot(after,after);
    strained|=std::abs(now-old)>1e-5*(std::max)(old,1e-12);}
   moved=strained;
  }
  for(unsigned j=0;j<3;++j){auto a=id[j];const auto u=sub(vertex(id[(j+1)%3]),vertex(a)),v=sub(vertex(id[(j+2)%3]),vertex(a));
   const double angle=std::atan2(length,dot(u,v));sum[a]=add(sum[a],mul(face,angle));changed[a]|=static_cast<std::uint8_t>(moved);}
 }
 for(unsigned i=0;i<sum.size();++i)if(changed[i]&&dot(sum[i],sum[i])>1e-20){
  const auto n=normal(sum[i]);for(unsigned j=0;j<3;++j)g.normals[i][j]=float(n[j]);}
 return true;
}
template<class A=std::allocator<characters::Quaternion>> inline PosePreview pose_surface(const Surface& rest,const std::vector<characters::Quaternion,A>& local){
 using namespace pose_detail;
 PosePreview out;const auto n=rest.skeleton.size();
 if(!rest.ok||!rest.skeleton.valid()||n>64||local.size()!=n||rest.geometry.vertices.size()!=rest.weights.size()||
    rest.geometry.vertices.size()!=rest.geometry.normals.size()||rest.weights.empty()||rest.weights.size()>200000||
    rest.geometry.indices.size()>1200000||rest.geometry.indices.size()%3)return out;
 mtb::memory::CreativeBuffer<V3> bind(n),posed(n);mtb::memory::CreativeBuffer<Q> global(n);mtb::memory::CreativeBuffer<DQ> skin(n);bool rigid_pose=true;unsigned roots=0;
 for(unsigned i=0;i<n;++i){const auto& b=rest.skeleton.bones()[i];const auto& a=local[i];
  // Generated bind pose uses unit scale and identity rotations. Reject other
  // bind poses rather than silently dropping shear/scale or rest rotations.
  if(b.scale.x!=1||b.scale.y!=1||b.scale.z!=1||b.rotation.x!=0||b.rotation.y!=0||b.rotation.z!=0||b.rotation.w!=1)return {};
  const V3 t{b.translation.x,b.translation.y,b.translation.z};Q q{a.x,a.y,a.z,a.w};
  const double length=std::sqrt(qdot(q,q));if(!std::isfinite(length)||length<1e-9)return {};q=qscale(q,1/length);
  if(b.parent<0){++roots;bind[i]=posed[i]=t;global[i]=q;}else{
   rigid_pose&=std::abs(q[0])+std::abs(q[1])+std::abs(q[2])<1e-12;
   const auto p=static_cast<unsigned>(b.parent);bind[i]=add(bind[p],t);posed[i]=add(posed[p],rotate(global[p],t));global[i]=qmul(global[p],q);}
  skin[i]=rigid(global[i],sub(posed[i],rotate(global[i],bind[i])));
 }
 out.geometry=rest.geometry;auto& g=out.geometry;
 for(auto idx:g.indices)if(idx>=g.vertices.size())return {};
 for(unsigned i=0;i<g.vertices.size();++i){
  double sum=0;
  for(unsigned k=0;k<4;++k){const auto w=rest.weights[i][k];if(w.joint>=n||!std::isfinite(w.weight)||w.weight<0)return {};sum+=w.weight;}
  if(std::abs(sum-1)>1e-5)return {};
 }
 const auto blended=[&](std::size_t i){
  std::array<DQ,4> transforms{};
  for(unsigned k=0;k<4;++k)transforms[k]=skin[rest.weights[i][k].joint];
  return blend(transforms,rest.weights[i]);
 };
 proc::Buffer posed_data;
 const bool accelerated=proc::run(posed_data,PoseDQ,g.vertices.size(),[&](std::size_t i,double* z){
  const auto q=blended(i);
  for(unsigned k=0;k<4;++k){z[k]=q.real[k];z[4+k]=q.dual[k];}
  for(unsigned k=0;k<3;++k){z[8+k]=g.vertices[i][k];z[11+k]=g.normals[i][k];}
 });
 for(unsigned i=0;i<g.vertices.size();++i){
  V3 pv,nv;
  if(accelerated){
   auto z=posed_data.data()+14*i;
   pv={z[0],z[1],z[2]};nv=normal({z[3],z[4],z[5]});
  }else{
  const auto q=blended(i);const auto p=g.vertices[i],v=g.normals[i];
  pv=transform(q,{p[0],p[1],p[2]});nv=normal(rotate(q.real,{v[0],v[1],v[2]}));
  }
  for(unsigned k=0;k<3;++k){if(!std::isfinite(pv[k])||std::abs(pv[k])>10000||!std::isfinite(nv[k]))return {};g.vertices[i][k]=float(pv[k]);g.normals[i][k]=float(nv[k]);}
 }
 // Rest surface intentionally has no UV/tangent atlas. Reject inconsistent input.
 if(!g.corner_tangent.empty()||!g.corner_uv.empty()||((!rigid_pose||roots!=1)&&!posed_normals(g,rest.geometry,true)))return {};
 out.ok=true;return out;
}
inline PosePreview bend_preview(const Surface& rest,double amount){
 if(!valid(amount)||!rest.ok)return {};
 mtb::memory::CreativeBuffer<characters::Quaternion> q(rest.skeleton.size());unsigned elbows=0;
 for(unsigned i=0;i<q.size();++i){const auto& n=rest.skeleton.bones()[i].name;
  if(n=="L_forearm"||n=="R_forearm"){const double half=(n[0]=='L'?-1.:1.)*amount*pi/4;
   q[i]={0,0,float(std::sin(half)),float(std::cos(half))};++elbows;}}
 if(elbows!=2)return {};return pose_surface(rest,q);
}
}
