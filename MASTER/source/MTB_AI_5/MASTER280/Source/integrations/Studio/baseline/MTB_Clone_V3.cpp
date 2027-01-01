// Copyright (c) 2026 MTBSTUDIOX
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>
using ID=std::uint64_t;
using Bytes=std::vector<unsigned char>;
struct Node { std::string name; std::vector<ID> edges; std::shared_ptr<const Bytes> asset; };
struct Less { bool operator()(ID a,ID b) const noexcept{return a<b;} };
using Graph=std::map<ID,Node,Less>;
class Scene {
 std::mutex mu; Graph g; ID next=1;
public:
 void add(ID id,Node n){std::lock_guard lock(mu); if(!id || !g.emplace(id,std::move(n)).second) throw std::invalid_argument("id");}
 Node get(ID id){std::lock_guard lock(mu);return g.at(id);}
 size_t size(){std::lock_guard lock(mu);return g.size();}
 ID clone(ID root,size_t budget,bool deep){
 std::lock_guard lock(mu); Graph staged; std::map<ID,ID> remap; std::vector<ID> todo; ID cursor=next;
 auto charge=[&](size_t n){if(n>budget)throw std::runtime_error("budget");budget-=n;};
 auto discover=[&](ID id){if(remap.contains(id))return; if(!g.contains(id))throw std::runtime_error("dangling"); charge(512); while(g.contains(cursor)){if(cursor==UINT64_MAX)throw std::overflow_error("id");++cursor;} if(cursor==UINT64_MAX)throw std::overflow_error("id");remap.emplace(id,cursor++);todo.push_back(id);};
 discover(root);
 for(size_t i=0;i<todo.size();++i){const auto& n=g.at(todo[i]);for(ID e:n.edges)discover(e);}
 std::map<const Bytes*,std::shared_ptr<const Bytes>> assets;
 for(ID id:todo){const auto& src=g.at(id);charge(src.name.size());if(src.edges.size()>budget/sizeof(ID))throw std::runtime_error("budget");charge(src.edges.size()*sizeof(ID));Node n=src;for(auto& e:n.edges)e=remap.at(e);if(deep&&n.asset){auto it=assets.find(n.asset.get());if(it==assets.end()){charge(n.asset->size());it=assets.emplace(n.asset.get(),std::make_shared<const Bytes>(*n.asset)).first;}n.asset=it->second;}staged.emplace(remap.at(id),std::move(n));}
 const ID result=remap.at(root);g.merge(staged);next=cursor;return result;
 }
};
double cosine(std::span<const double>a,std::span<const double>b){if(a.size()!=b.size()||a.empty())throw std::invalid_argument("dimensions");double sa=0,sb=0;for(size_t i=0;i<a.size();++i){if(!std::isfinite(a[i])||!std::isfinite(b[i]))throw std::invalid_argument("finite");sa=std::max(sa,std::abs(a[i]));sb=std::max(sb,std::abs(b[i]));}if(sa==0||sb==0)throw std::invalid_argument("zero norm");double d=0,x=0,y=0;for(size_t i=0;i<a.size();++i){double u=a[i]/sa,v=b[i]/sb;d+=u*v;x+=u*u;y+=v*v;}return std::clamp(d/std::sqrt(x)/std::sqrt(y),-1.0,1.0);}
// Bounded rank-based clonal selection, elitist minimization.
template<class F> std::vector<double> optimize(F f,size_t dims,size_t pop,size_t generations,ID seed){if(!dims||dims>256||!pop||pop>256||generations>1000)throw std::invalid_argument("limits");std::mt19937_64 rng(seed);std::uniform_real_distribution<double> init(-5,5);std::normal_distribution<double> noise(0,.5);using A=std::pair<double,std::vector<double>>;std::vector<A> p;auto eval=[&](std::vector<double> x){double v=f(std::span<const double>(x));if(!std::isfinite(v))throw std::runtime_error("objective");return A{v,std::move(x)};};for(size_t i=0;i<pop;++i){std::vector<double>x(dims);for(auto& v:x)v=init(rng);p.push_back(eval(std::move(x)));}for(size_t t=0;t<generations;++t){std::sort(p.begin(),p.end());auto q=p;for(size_t i=0;i<pop;++i){double rate=std::exp(-2.0/(1.0+static_cast<double>(i)));for(size_t j=0;j<std::max(size_t{1},pop/(2*(i+1)));++j){auto x=p[i].second;for(auto& v:x)v=std::clamp(v+rate*noise(rng),-5.0,5.0);q.push_back(eval(std::move(x)));}}std::sort(q.begin(),q.end());q.resize(pop);p=std::move(q);}return std::min_element(p.begin(),p.end())->second;}
void check(bool x){if(!x)throw std::runtime_error("test failed");}
int main(){Scene s;auto a=std::make_shared<const Bytes>(Bytes{1,2});s.add(1,{"a",{2},a});s.add(2,{"b",{1},a});ID r=s.clone(1,10000,true);auto n=s.get(r);auto b=s.get(n.edges.at(0));check(b.edges.at(0)==r);check(n.asset==b.asset&&n.asset!=a);check(s.size()==4);try{s.clone(1,1,true);throw std::logic_error("expected failure");}catch(const std::runtime_error&){}check(s.size()==4);s.add(99,{"bad",{98},{}});try{s.clone(99,10000,false);throw std::logic_error("expected failure");}catch(const std::runtime_error&){}check(s.size()==5);double v[]={1,2};check(std::abs(cosine(v,v)-1)<1e-12);auto x=optimize([](auto z){double f=0;for(double t:z)f+=t*t;return f;},3,24,60,42);double f=0;for(double t:x)f+=t*t;check(f<0.1);std::cout<<"PASS: cycle, asset alias, budget rollback, dangling rollback, cosine, optimizer\n";}
