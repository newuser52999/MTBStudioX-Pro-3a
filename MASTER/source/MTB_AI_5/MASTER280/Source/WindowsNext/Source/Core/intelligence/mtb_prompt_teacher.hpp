// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Independent native categorical reference. No website code or training examples.
#pragma once
#include <array>
#include <cstdint>
#include <cmath>
#include <cstddef>

namespace mtb::ai::prompt {
enum class Domain:std::uint8_t {Image,Video,Stage,Audio,Mesh,Character,Movie,MusicPlan,Count};
enum class Theme:std::uint8_t {Natural,Industrial,Fantasy,Futuristic,Count};
constexpr std::size_t domains=8,themes=4,fields=3,options=4,rows=domains*themes*fields;
using Row=std::array<std::uint8_t,options>;
using Bank=std::array<Row,rows>;
constexpr std::size_t train_per_row=2048,holdout_per_row=1024;
constexpr bool valid(Domain d,Theme t){return static_cast<unsigned>(d)<domains&&static_cast<unsigned>(t)<themes;}
constexpr std::size_t row_index(Domain d,Theme t,unsigned field){return (static_cast<unsigned>(d)*themes+static_cast<unsigned>(t))*fields+field;}
// SplitMix64 with rejection sampling: deterministic unsigned arithmetic.
inline std::uint64_t next(std::uint64_t& state){
 auto z=(state+=0x9e3779b97f4a7c15ull);
 z=(z^(z>>30))*0xbf58476d1ce4e5b9ull;z=(z^(z>>27))*0x94d049bb133111ebull;return z^(z>>31);
}
inline unsigned bounded(std::uint64_t& s,unsigned n){
 if(!n)return 0;
 const auto threshold=(std::uint64_t(0)-n)%n;
 std::uint64_t x;do{x=next(s);}while(x<threshold);return static_cast<unsigned>(x%n);
}
inline unsigned sum(const Row& r){unsigned n=0;for(auto x:r)n+=x;return n;}
inline unsigned sample(const Row& r,std::uint64_t& s){
 auto k=bounded(s,sum(r));
 for(unsigned j=0;j<options;++j){if(k<r[j])return j;k-=r[j];}return 0;
}
// Original manually authored preferences: first categorical field selects
// a local asset family or story role; others select detail and scale.
inline Row reference(Domain d,Theme t,unsigned f){
 constexpr unsigned preferred[domains][themes]={
 {2,1,0,3}, // material
 {0,2,1,3}, // cinematic pacing
 {0,1,2,3}, // level emphasis
 {2,0,3,1}, // sound family
 {1,0,2,3}, // mesh silhouette
 {0,1,2,3}, // character role
 {0,1,2,3}, // movie structure
 {0,1,2,3}  // music brief (text only)
 };
 if(!valid(d,t)||f>=fields)return {1,1,1,1};
 const auto di=static_cast<unsigned>(d),ti=static_cast<unsigned>(t);
 const unsigned peak=f==0?preferred[di][ti]:(f==1?(1+ti+di%2)%4:(di+2*ti)%4);
 Row r{3,3,3,3};r[peak]+=22;r[(peak+1)%4]+=8;r[(peak+3)%4]+=3;return r;
}
inline Bank train(){
 Bank bank{};
 for(unsigned d=0;d<domains;++d)for(unsigned t=0;t<themes;++t)for(unsigned f=0;f<fields;++f){
  const auto i=row_index(static_cast<Domain>(d),static_cast<Theme>(t),f);
  std::uint64_t state=std::uint64_t(0xa83d9728d6314c09ull)^std::uint64_t(i)*0x9e3779b97f4a7c15ull;
  const auto ref=reference(static_cast<Domain>(d),static_cast<Theme>(t),f);
  // Laplace-smoothed categorical counts, then largest-remainder 8-bit quantisation.
  std::array<unsigned,4> count{1,1,1,1},rem{};
  for(std::size_t k=0;k<train_per_row;++k)++count[sample(ref,state)];
  unsigned total=0;
  for(unsigned j=0;j<4;++j){auto n=count[j]*255u;bank[i][j]=static_cast<std::uint8_t>(n/(train_per_row+4));rem[j]=n%(train_per_row+4);total+=bank[i][j];}
  while(total<255){unsigned best=0;for(unsigned j=1;j<4;++j)if(rem[j]>rem[best])best=j;++bank[i][best];rem[best]=0;++total;}
 }
 return bank;
}
struct Report{bool accepted=false;std::size_t samples=0,passed_rows=0;double nll=0,uniform_nll=0,max_probability_error=0;};
inline Report verify(const Bank& bank){
 Report r;double nll=0;
 for(unsigned d=0;d<domains;++d)for(unsigned t=0;t<themes;++t)for(unsigned f=0;f<fields;++f){
  const auto i=row_index(static_cast<Domain>(d),static_cast<Theme>(t),f);const auto& q=bank[i];
  if(sum(q)!=255)return r;
  for(auto x:q)if(!x)return r;
  const auto ref=reference(static_cast<Domain>(d),static_cast<Theme>(t),f);
  // Independent PRNG stream and held-out categorical labels.
  std::uint64_t state=std::uint64_t(0x6f73018dc269a187ull)^std::uint64_t(i)*0xbf58476d1ce4e5b9ull;
  double rowloss=0;
  for(std::size_t k=0;k<holdout_per_row;++k)rowloss-=std::log(q[sample(ref,state)]/255.0);
  double error=0;for(unsigned j=0;j<4;++j){const auto e=std::abs(q[j]/255.0-ref[j]/double(sum(ref)));if(e>error)error=e;}
  if(error>r.max_probability_error)r.max_probability_error=error;
  if(rowloss/holdout_per_row<std::log(4.)&&error<=.055)++r.passed_rows;
  nll+=rowloss;r.samples+=holdout_per_row;
 }
 r.nll=nll/r.samples;r.uniform_nll=std::log(4.);
 r.accepted=r.passed_rows==rows&&r.nll<r.uniform_nll;return r;
}
} // namespace mtb::ai::prompt
