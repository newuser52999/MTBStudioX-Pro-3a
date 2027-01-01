#pragma once
#include "capsule_box.hpp"
#include <future>
#include <chrono>
#include <memory>
#include "bounds_pool.hpp"
namespace mtbx::core {
using ExpandedBody=std::variant<SphereBody,BoxBody,CapsuleBody,OrientedBox>;
template<class T> inline auto& expanded_base(T& x){if constexpr(std::is_same_v<std::decay_t<decltype(x)>,OrientedBox>)return x.box;else return x;}
inline Vec ob_local(Vec v,const std::array<Vec,3>& axes){return {ob_dot(v,axes[0]),ob_dot(v,axes[1]),ob_dot(v,axes[2])};}
inline Vec ob_world(Vec v,const std::array<Vec,3>& a){return ex_add(ex_add(ex_add({},a[0],v.x),a[1],v.y),a[2],v.z);}
template<class T> inline bool resolve_against_oriented(T& a,OrientedBox& b,double e){
 auto axes=ob_axes(b);auto local=a;auto box=b.box;box.body.position={};local.body.position=ob_local(ex_add(a.body.position,b.box.body.position,-1),axes);
 if constexpr(std::is_same_v<T,CapsuleBody>){local.a=ob_local(a.a,axes);local.b=ob_local(a.b,axes);}
 BoxContact c;if constexpr(std::is_same_v<T,CapsuleBody>)c=capsule_box_contact(local,box);else c=sphere_box_contact(local,box);
 c.normal=ob_world(c.normal,axes);return resolve_contact(a.body,b.box.body,c,e);
}
inline bool expanded_pair(ExpandedBody& a,ExpandedBody& b,double e){return std::visit([&](auto& x,auto& y) -> bool {using A=std::decay_t<decltype(x)>;using B=std::decay_t<decltype(y)>;
 if constexpr(std::is_same_v<A,SphereBody>&&std::is_same_v<B,SphereBody>)return resolve_spheres(x.body,x.radius,y.body,y.radius,e);
 else if constexpr(std::is_same_v<A,BoxBody>&&std::is_same_v<B,BoxBody>)return resolve_boxes(x,y,e);
 else if constexpr(std::is_same_v<A,SphereBody>&&std::is_same_v<B,BoxBody>)return resolve_mixed(x,y,e);
 else if constexpr(std::is_same_v<A,BoxBody>&&std::is_same_v<B,SphereBody>)return resolve_mixed(y,x,e);
 else if constexpr(std::is_same_v<A,CapsuleBody>&&std::is_same_v<B,CapsuleBody>)return resolve_capsule_pair(x,y,e);
 else if constexpr(std::is_same_v<A,CapsuleBody>&&std::is_same_v<B,BoxBody>)return resolve_capsule_box(x,y,e);
 else if constexpr(std::is_same_v<A,BoxBody>&&std::is_same_v<B,CapsuleBody>)return resolve_capsule_box(y,x,e);
 else if constexpr(std::is_same_v<A,CapsuleBody>&&std::is_same_v<B,SphereBody>)return resolve_capsule_sphere(x,y,e);
 else if constexpr(std::is_same_v<A,SphereBody>&&std::is_same_v<B,CapsuleBody>)return resolve_capsule_sphere(y,x,e);
 else if constexpr(std::is_same_v<A,OrientedBox>&&std::is_same_v<B,OrientedBox>)return resolve_oriented_boxes(x,y,e);
 else if constexpr(std::is_same_v<A,OrientedBox>&&std::is_same_v<B,BoxBody>){OrientedBox z{y,{1,0,0,0}};bool hit=resolve_oriented_boxes(x,z,e);y=z.box;return hit;}
 else if constexpr(std::is_same_v<A,BoxBody>&&std::is_same_v<B,OrientedBox>){OrientedBox z{x,{1,0,0,0}};bool hit=resolve_oriented_boxes(z,y,e);x=z.box;return hit;}
 else if constexpr(std::is_same_v<B,OrientedBox>)return resolve_against_oriented(x,y,e);
 else if constexpr(std::is_same_v<A,OrientedBox>)return resolve_against_oriented(y,x,e);
 else throw std::invalid_argument("unsupported shape pair");},a,b);}
struct ExpandedBounds { Vec lo,hi; };
inline ExpandedBounds expanded_bounds(const ExpandedBody& b){return std::visit([](const auto& x){
 using T=std::decay_t<decltype(x)>;const auto& z=expanded_base(x);Vec p=z.body.position,lo{},hi{};
 if constexpr(std::is_same_v<T,CapsuleBody>){if(!finite(x.a)||!finite(x.b)||!std::isfinite(x.radius)||x.radius<=0)throw std::invalid_argument("capsule bounds");lo={std::min(x.a.x,x.b.x)-x.radius,std::min(x.a.y,x.b.y)-x.radius,std::min(x.a.z,x.b.z)-x.radius};hi={std::max(x.a.x,x.b.x)+x.radius,std::max(x.a.y,x.b.y)+x.radius,std::max(x.a.z,x.b.z)+x.radius};}
 else {Vec h{};if constexpr(std::is_same_v<T,OrientedBox>)h=oriented_bounds(x);else if constexpr(std::is_same_v<T,BoxBody>){validate_box(x);h=x.half;}else{if(!std::isfinite(x.radius)||x.radius<=0)throw std::invalid_argument("sphere bounds");h={x.radius,x.radius,x.radius};}lo={-h.x,-h.y,-h.z};hi=h;}
 lo=ex_add(p,lo);hi=ex_add(p,hi);if(!finite(lo)||!finite(hi))throw std::overflow_error("expanded bounds");return ExpandedBounds{lo,hi};},b);}
inline void parallel_bounds(const std::vector<ExpandedBody>& bodies, std::vector<ExpandedBounds>& out, unsigned workers, BoundsPool* pool=nullptr){
 if(workers==0||workers>64)throw std::invalid_argument("worker count");
 out.resize(bodies.size());
 if(bodies.empty())return;
 const auto n=std::min<std::size_t>(workers,bodies.size());
 if(n==1){for(std::size_t i=0;i<bodies.size();++i)out[i]=expanded_bounds(bodies[i]);return;}
 std::vector<std::future<void>> jobs; jobs.reserve(n);
 try{for(std::size_t k=0;k<n;++k){auto begin=bodies.size()*k/n,end=bodies.size()*(k+1)/n;auto task=[&,begin,end]{for(auto i=begin;i<end;++i)out[i]=expanded_bounds(bodies[i]);};jobs.push_back(pool?pool->submit(task):std::async(std::launch::async,task));}}catch(...){for(auto& job:jobs)job.wait();throw;}
 for(auto& job:jobs)job.wait();
 for(auto& job:jobs)job.get();
}
struct ExpandedWorkspace { std::vector<ExpandedBounds> bounds; std::vector<std::size_t> order; std::vector<std::pair<std::size_t,std::size_t>> pairs; std::shared_ptr<BoundsPool> pool; std::vector<ExpandedBody> staging; };
inline const auto& expanded_candidates(const std::vector<ExpandedBody>& bodies, ExpandedWorkspace& w,unsigned workers=1){
 auto& bounds=w.bounds;auto& order=w.order;auto& pairs=w.pairs;bounds.clear();order.clear();pairs.clear();bounds.reserve(bodies.size());order.reserve(bodies.size());if(workers>1&&workers<=64&&bodies.size()>1){auto n=static_cast<unsigned>(std::min<std::size_t>(workers,bodies.size()));if(!w.pool||w.pool->size()!=n)w.pool=std::make_shared<BoundsPool>(n);}parallel_bounds(bodies,bounds,workers,w.pool.get());for(std::size_t i=0;i<bodies.size();++i)order.push_back(i);
 std::stable_sort(order.begin(),order.end(),[&](auto a,auto b){return bounds[a].lo.x<bounds[b].lo.x;});
 for(std::size_t i=0;i<order.size();++i)for(std::size_t j=i+1;j<order.size();++j){auto a=order[i],b=order[j];const auto& x=bounds[a];const auto& y=bounds[b];if(y.lo.x>x.hi.x)break;if(x.lo.y>y.hi.y||y.lo.y>x.hi.y||x.lo.z>y.hi.z||y.lo.z>x.hi.z)continue;pairs.emplace_back(std::min(a,b),std::max(a,b));}
 std::sort(pairs.begin(),pairs.end());return pairs;
}
inline auto expanded_candidates(const std::vector<ExpandedBody>& bodies){ExpandedWorkspace w;expanded_candidates(bodies,w);return std::move(w.pairs);}
struct ExpandedDiagnostics { std::size_t bodies{}, candidates{}, resolved{}, active_contacts{}; unsigned iterations{}, workers{}; double elapsed_ms{}; };
inline void step_expanded(std::vector<ExpandedBody>& bodies,ContactCache& cache,ExpandedWorkspace& workspace,Vec gravity,double dt,double e,unsigned iterations=4,unsigned workers=1,ExpandedDiagnostics* diagnostics=nullptr){
 const auto start=std::chrono::steady_clock::now(); ExpandedDiagnostics stats{}; stats.bodies=bodies.size();stats.iterations=iterations;stats.workers=workers;
 if(!finite(gravity)||!std::isfinite(dt)||dt<=0||dt>0.1||!std::isfinite(e)||e<0||e>1||iterations==0||iterations>64)throw std::invalid_argument("scene");
 auto& next=workspace.staging;next.assign(bodies.begin(),bodies.end());auto contacts=cache;std::set<std::uint64_t> ids;
 for(auto& b:next)std::visit([&](auto& x){auto& z=expanded_base(x);if(!ids.insert(z.id).second)throw std::invalid_argument("duplicate id");step(z.body,z.force,gravity,dt);},b);
 contacts.begin();for(unsigned k=0;k<iterations;++k){const auto& pairs=expanded_candidates(next,workspace,workers);stats.candidates+=pairs.size();for(auto [i,j]:pairs)if(expanded_pair(next[i],next[j],e)){++stats.resolved;auto id=[](auto& x){return expanded_base(x).id;};contacts.touch(std::visit(id,next[i]),std::visit(id,next[j]));}}contacts.end();bodies.swap(next);cache=std::move(contacts);stats.active_contacts=cache.size();stats.elapsed_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();if(diagnostics)*diagnostics=stats;
}
inline void step_expanded(std::vector<ExpandedBody>& bodies,ContactCache& cache,Vec gravity,double dt,double e,unsigned iterations=4,unsigned workers=1){
 ExpandedWorkspace workspace;step_expanded(bodies,cache,workspace,gravity,dt,e,iterations,workers);
}

}
