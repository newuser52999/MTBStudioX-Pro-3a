// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Original bounded implicit fusion of the existing character's rest proxies.
// No scans, external assets, or new skeleton/inference runtime.
#pragma once
#include "../mtb_shared_pool.hpp"
#include "mtb_character_v1.hpp"
#include <unordered_map>
#include <memory_resource>

namespace mtb::ai::creative::character_v1 {
struct Surface {
 bool ok=false;MeshLod geometry;characters::Skeleton skeleton;
 mtb::memory::CreativeBuffer<std::array<SkinInfluence,4>> weights;
};
namespace surface_detail {
// Chunk the transient node allocations so the UMA lock is taken per slab.
class SurfaceSlabs final : public std::pmr::memory_resource {
 using Unit=std::max_align_t;
 mtb::memory::PoolAllocator<Unit,mtb::memory::PoolUse::Scratch> pool_;
 void* do_allocate(std::size_t bytes,std::size_t alignment) override {
  if(alignment>alignof(Unit))throw std::bad_alloc();
  return pool_.allocate(1+(bytes?bytes-1:0)/sizeof(Unit));
 }
 void do_deallocate(void* p,std::size_t bytes,std::size_t) override {
  pool_.deallocate(static_cast<Unit*>(p),1+(bytes?bytes-1:0)/sizeof(Unit));
 }
 bool do_is_equal(const std::pmr::memory_resource& other)const noexcept override{return this==&other;}
};
struct Ellipsoid{V3 center,scale;unsigned joint;};
inline double field_one(const Ellipsoid& e,const V3& p){
 const auto d=sub(p,e.center);V3 q{d[0]/e.scale[0],d[1]/e.scale[1],d[2]/e.scale[2]};
 return (std::sqrt(dot(q,q))-1)*(std::min)({e.scale[0],e.scale[1],e.scale[2]});
}
inline double smooth_min(double a,double b,double k){
#ifdef MTB_HM24_CREATIVE
 if(k==0.)return (std::min)(a,b);
 if(!(k>0.)||!std::isfinite(k))throw std::invalid_argument("blend radius");
 const double lo=(std::min)(a,b),hi=(std::max)(a,b);
 if(lo<0. && hi>0. && (hi>=k || -lo>=k || hi>=k+lo))return lo;
#endif
 const double h=(std::max)(k-std::abs(a-b),0.)/k;
 return (std::min)(a,b)-h*h*k*.25;
}
inline mtb::memory::CreativeBuffer<Ellipsoid> ellipsoids(const Asset& a){
 mtb::memory::CreativeBuffer<Ellipsoid> e;if(!a.ok||!a.skeleton.valid()||a.parts.size()>64)return e;
 mtb::memory::CreativeBuffer<V3> pos(a.skeleton.size());
 for(unsigned i=0;i<pos.size();++i){const auto& b=a.skeleton.bones()[i];
  pos[i]={b.translation.x,b.translation.y,b.translation.z};if(b.parent>=0)pos[i]=add(pos[i],pos[b.parent]);}
 for(const auto& p:a.parts){
  if(p.joint>=pos.size()||!(p.scale.x>0&&p.scale.y>0&&p.scale.z>0)||
   !std::isfinite(p.scale.x+p.scale.y+p.scale.z+p.local_offset.x+p.local_offset.y+p.local_offset.z))return {};
  e.push_back({add(pos[p.joint],{p.local_offset.x,p.local_offset.y,p.local_offset.z}),{p.scale.x,p.scale.y,p.scale.z},p.joint});
 }return e;
}
}
// Local projected Jacobi descent of a skin-weight Dirichlet energy.
// Keep each vertex's original four-joint support and high-confidence anchors.
// This is a bounded surface relaxation, not a volumetric biharmonic solver.
inline bool normalize_skin(std::array<SkinInfluence,4>& skin,const std::array<double,4>& weights){
  const double sum=h30::sum(weights);
  if(!(sum>0)||!std::isfinite(sum))return false;
  std::array<double,4> rounded{};
  for(unsigned j=0;j<4;++j){skin[j].weight=float(weights[j]/sum);rounded[j]=skin[j].weight;}
  // Correct only one existing nonzero influence, with deterministic tie handling.
  const double total=h30::sum(rounded);
  double best_residual=std::abs(total-1.0);unsigned correction=4;float replacement=0.f;
  for(unsigned j=0;j<4;++j)if(rounded[j]>0.0){
   const float candidate=float(rounded[j]+(1.0-total));
   if(candidate<0.f||candidate>1.f)continue;
   const double residual=std::abs(total-rounded[j]+double(candidate)-1.0);
   if(residual<best_residual){best_residual=residual;correction=j;replacement=candidate;}
  }
  if(correction<4)skin[correction].weight=replacement;
  return true;
}
inline double skin_energy(const Surface& s){
 double energy=0;
 for(std::size_t j=0;j<s.geometry.indices.size();j+=3)for(unsigned k=0;k<3;++k){
  const auto a=s.geometry.indices[j+k],b=s.geometry.indices[j+(k+1)%3];
  const auto& x=s.weights[a];const auto& y=s.weights[b];double z=0;
  for(auto u:x){double v=0;for(auto t:y)if(t.joint==u.joint)v+=t.weight;z+=u.weight*(u.weight-2*v);}
  for(auto v:y)z+=double(v.weight)*v.weight;
  energy+=z;
 }
 return (std::max)(0.,energy);
}
inline bool relax_skin(Surface& s){
 const auto n=s.weights.size();if(n==0||n!=s.geometry.vertices.size()||n>200000)return false;
 for(auto i:s.geometry.indices)if(i>=n)return false;
 if(s.geometry.indices.size()%3)return false;
 const auto old=s.weights;
 mtb::memory::CreativeBuffer<std::array<double,4>> accum(n);mtb::memory::CreativeBuffer<unsigned> degree(n);
 auto before=skin_energy(s);
 for(unsigned pass=0;pass<4;++pass){
  std::fill(accum.begin(),accum.end(),std::array<double,4>{});std::fill(degree.begin(),degree.end(),0u);
  for(std::size_t j=0;j<s.geometry.indices.size();j+=3)for(unsigned k=0;k<3;++k){
   const auto i=s.geometry.indices[j+k],l=s.geometry.indices[j+(k+1)%3];
   for(auto edge:{std::pair{i,l},std::pair{l,i}}){++degree[edge.first];
    for(unsigned q=0;q<4;++q)for(auto v:s.weights[edge.second])
     if(v.joint==s.weights[edge.first][q].joint)accum[edge.first][q]+=v.weight;
   }
  }
  auto trial=s.weights;
  for(std::size_t i=0;i<n;++i){
   if(!degree[i]||old[i][0].weight>=.97f)continue;
   std::array<double,4> values{};
   for(unsigned j=0;j<4;++j)
    values[j]=.25*old[i][j].weight+.35*s.weights[i][j].weight+.4*accum[i][j]/degree[i];
   if(!normalize_skin(trial[i],values))return false;
  }
  s.weights.swap(trial);auto after=skin_energy(s);
  if(!std::isfinite(after)||after>before){s.weights.swap(trial);break;}before=after;
 }
 return true;
}
inline Surface build_surface(const Asset& a,unsigned resolution=64,bool smooth_weights=true){
 using namespace surface_detail;Surface out;
 if(resolution<40||resolution>96)return out;
 const auto e=ellipsoids(a);if(e.empty())return out;
 V3 lo{1e8,1e8,1e8},hi{-1e8,-1e8,-1e8};
 for(auto& p:e)for(unsigned j=0;j<3;++j){lo[j]=(std::min)(lo[j],p.center[j]-p.scale[j]);hi[j]=(std::max)(hi[j],p.center[j]+p.scale[j]);}
 const double height=hi[1]-lo[1];if(!(height>.5&&height<4))return {};
 const double h=height/resolution,k=.016*height;
 std::array<unsigned,3> dim{};for(unsigned j=0;j<3;++j){
  lo[j]-=k*3+2*h;hi[j]+=k*3+2*h;const double n=std::ceil((hi[j]-lo[j])/h)+1;
  if(!std::isfinite(n)||n<3||n>180)return {};dim[j]=static_cast<unsigned>(n);
 }
 const std::size_t count=std::size_t(dim[0])*dim[1]*dim[2];if(count>1500000)return {};
 const auto index=[&](unsigned x,unsigned y,unsigned z){return std::uint32_t((z*dim[1]+y)*dim[0]+x);};
 const auto point=[&](std::uint32_t id)->V3{return {lo[0]+(id%dim[0])*h,lo[1]+((id/dim[0])%dim[1])*h,lo[2]+(id/(dim[0]*dim[1]))*h};};
 // Connect each original anatomical proxy to its nearest represented
 // ancestor. Narrow smooth capsule bridges prevent detached rest islands
 // at the elbows, ankles and pelvis while retaining the original proportions.
 struct Bridge{V3 a,b;double radius;};
 mtb::memory::CreativeBuffer<Bridge> bridges;
 for(unsigned i=0;i<e.size();++i){int parent=a.skeleton.bones()[e[i].joint].parent;
  while(parent>=0){auto it=std::find_if(e.begin(),e.end(),[&](const auto& z){return z.joint==unsigned(parent);});
   if(it!=e.end()){const auto& cur=e[i];const double r=.75*(std::min)({cur.scale[0],cur.scale[1],cur.scale[2],it->scale[0],it->scale[1],it->scale[2]});
    bridges.push_back({cur.center,it->center,r});break;
   }parent=a.skeleton.bones()[parent].parent;
  }
 }
 const auto field=[&](const V3& p){double d=field_one(e[0],p);for(unsigned i=1;i<e.size();++i)d=smooth_min(d,field_one(e[i],p),k);
  for(const auto& b:bridges){const auto v=sub(b.b,b.a),q=sub(p,b.a);const double t=std::clamp(dot(q,v)/(std::max)(1e-20,dot(v,v)),0.,1.);
   const auto delta=sub(q,mul(v,t));d=smooth_min(d,std::sqrt(dot(delta,delta))-b.radius,k);}
  return d;};
 mtb::memory::CreativeBuffer<float> samples(count);
 for(std::uint32_t i=0;i<count;++i){double f=field(point(i));if(!std::isfinite(f))return {};
  if(std::abs(f)<.002*h)f=std::copysign(.002*h,f);samples[i]=static_cast<float>(f);}
 // All boundary samples must be outside, otherwise the grid would clip a surface.
 for(unsigned z=0;z<dim[2];++z)for(unsigned y=0;y<dim[1];++y)for(unsigned x=0;x<dim[0];++x)
  if((x==0||y==0||z==0||x+1==dim[0]||y+1==dim[1]||z+1==dim[2])&&samples[index(x,y,z)]<=0)return {};
 surface_detail::SurfaceSlabs slabs;
 std::pmr::monotonic_buffer_resource arena(&slabs);
 std::pmr::unordered_map<std::uint64_t,std::uint32_t> cache(&arena);cache.reserve(32768);
 auto& mesh=out.geometry;
 bool overflow=false;
 const auto vertex=[&](std::uint32_t x,std::uint32_t y){
  if(x>y)std::swap(x,y);const auto key=(std::uint64_t(x)<<32)|y;
  auto old=cache.find(key);if(old!=cache.end())return old->second;
  if(mesh.vertices.size()>=200000){overflow=true;return std::uint32_t(0);}
  const auto t=double(samples[x])/(double(samples[x])-samples[y]);auto p=add(point(x),mul(sub(point(y),point(x)),t));
  // Bounded secant refinement on the shared edge. Retain only residual reductions.
  double residual=field(p);
  for(int pass=0;pass<3 && std::abs(residual)>1e-9;++pass){
   const auto end=(residual<0)==(samples[x]<0)?y:x;
   const double alpha=residual/(residual-samples[end]);
   if(!(alpha>0 && alpha<1))break;
   const auto next=add(p,mul(sub(point(end),p),alpha));
   const auto value=field(next);
   if(!(std::abs(value)<std::abs(residual)))break;
   p=next;residual=value;
  }
  const auto id=static_cast<std::uint32_t>(mesh.vertices.size());cache.emplace(key,id);
  mesh.vertices.push_back({float(p[0]),float(p[1]),float(p[2])});
  V3 grad{};for(unsigned i=0;i<3;++i){// Fourth-order centered derivative where the field is smooth.
   const auto delta=[&](double step){auto lo=p,hi=p;lo[i]-=step;hi[i]+=step;return field(hi)-field(lo);};
   const double coarse=delta(.25*h),fine=2*delta(.125*h);
   grad[i]=std::abs(fine-coarse)<.05*h?(4*fine-coarse)/3:coarse;}
  const auto n=normal(grad);mesh.normals.push_back({float(n[0]),float(n[1]),float(n[2])});
  // Compact-support influence from nearest original anatomical proxy fields.
  std::array<std::pair<double,unsigned>,4> best{};for(auto& b:best)b={1e100,0};
  for(const auto& part:e){const double d=std::abs(field_one(part,p));for(unsigned j=0;j<4;++j)if(d<best[j].first){
   for(unsigned l=3;l>j;--l)best[l]=best[l-1];best[j]={d,part.joint};break;}}
  std::array<SkinInfluence,4> skin{};std::array<double,4> weights{};
  for(unsigned j=0;j<4;++j){const double t0=std::clamp(1-(best[j].first-best[0].first)/(3*k),0.,1.);const double w=smooth(t0);
   skin[j]={static_cast<std::uint16_t>(best[j].second),0.f};weights[j]=w;}
  if(!normalize_skin(skin,weights)){overflow=true;return id;}
  out.weights.push_back(skin);
  return id;
 };
 const auto pv=[&](std::uint32_t i)->V3{auto p=mesh.vertices[i];return {p[0],p[1],p[2]};};
 const auto tri=[&](std::uint32_t x,std::uint32_t y,std::uint32_t z,V3 outside){
  if(overflow||mesh.indices.size()>=1200000){overflow=true;return;}
  const auto n=cross(sub(pv(y),pv(x)),sub(pv(z),pv(x)));
  if(dot(n,outside)<0)std::swap(y,z);mesh.indices.insert(mesh.indices.end(),{x,y,z});
 };
 // Freudenthal decomposition along the same body diagonal in every cell:
 // neighbouring faces have identical subdivisions and share cached edges.
 constexpr unsigned tet[6][4]={{0,1,3,7},{0,3,2,7},{0,2,6,7},{0,6,4,7},{0,4,5,7},{0,5,1,7}};
 for(unsigned z=0;z+1<dim[2];++z)for(unsigned y=0;y+1<dim[1];++y)for(unsigned x=0;x+1<dim[0];++x){
  std::uint32_t c[8];unsigned inside=0;for(unsigned j=0;j<8;++j){c[j]=index(x+(j&1),y+((j>>1)&1),z+((j>>2)&1));inside+=samples[c[j]]<0;}
  if(inside==0||inside==8)continue;
  for(auto& t:tet){std::uint32_t in[4],ex[4];unsigned ni=0,no=0;V3 pi{},po{};
   for(unsigned j:t){auto id=c[j];if(samples[id]<0){in[ni++]=id;pi=add(pi,point(id));}else{ex[no++]=id;po=add(po,point(id));}}
   if(!ni||!no)continue;const auto d=sub(mul(po,1./no),mul(pi,1./ni));
   if(ni==1){const auto a0=vertex(in[0],ex[0]),b=vertex(in[0],ex[1]),c0=vertex(in[0],ex[2]);tri(a0,b,c0,d);}
   else if(no==1){const auto a0=vertex(in[0],ex[0]),b=vertex(in[1],ex[0]),c0=vertex(in[2],ex[0]);tri(a0,b,c0,d);}
   else {auto a0=vertex(in[0],ex[0]),b=vertex(in[0],ex[1]),c0=vertex(in[1],ex[0]),d0=vertex(in[1],ex[1]);
    tri(a0,b,c0,d);tri(c0,b,d0,d);}
   if(overflow)return {};
  }
 }
 if(mesh.indices.empty())return {};
 // Fail closed on non-manifold, disconnected or numerically collapsed triangles.
 struct Edge{unsigned count=0;int direction=0;};
 std::pmr::unordered_map<std::uint64_t,Edge> edges(&arena);edges.reserve(mesh.indices.size()/2);
 mtb::memory::CreativeBuffer<std::uint32_t> parent(mesh.vertices.size());
 for(std::uint32_t i=0;i<parent.size();++i)parent[i]=i;
 const auto root=[&](std::uint32_t x){while(parent[x]!=x){parent[x]=parent[parent[x]];x=parent[x];}return x;};
 for(std::size_t i=0;i<mesh.indices.size();i+=3){
  const auto x=mesh.indices[i],y=mesh.indices[i+1],z=mesh.indices[i+2];
  const auto n=cross(sub(pv(y),pv(x)),sub(pv(z),pv(x)));
  if(x==y||y==z||x==z||!(dot(n,n)>1e-23))return {};
  for(const auto side:{std::pair{x,y},std::pair{y,z},std::pair{z,x}}){
   const auto key=(std::uint64_t((std::min)(side.first,side.second))<<32)|(std::max)(side.first,side.second);
   auto& e0=edges[key];++e0.count;e0.direction+=side.first<side.second?1:-1;
  }
  parent[root(y)]=root(x);parent[root(z)]=root(x);
 }
 for(const auto& edge:edges)if(edge.second.count!=2||edge.second.direction!=0)return {};
 const auto r0=root(0);for(std::uint32_t i=1;i<parent.size();++i)if(root(i)!=r0)return {};

 // Surface is a position/normal/skin mesh, not the existing UV proxy atlas.
 out.skeleton=a.skeleton;if(smooth_weights&&!relax_skin(out))return {};out.ok=true;return out;
}
} // namespace mtb::ai::creative::character_v1
