// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
// Fictional, rigid-part character blockout; shares Creative's mesh/LOD decoder
// and the existing character Skeleton type. Not a realistic human scan model.
#pragma once
#include "../mtb_shared_pool.hpp"
#include "mtb_creative_assets.hpp"
#include "mtb_character_v1_weights.hpp"
#include "../character_skeleton.hpp"
namespace mtb::ai::creative::character_v1 {
using Proportions=std::array<double,6>;
inline constexpr std::size_t payload_bytes=sizeof(scales)+sizeof(coefficients);
static_assert(payload_bytes==2928,"character V1 weight payload");
inline Proportions reference(const Input& i){
 const auto h=i[0],b=i[1],s=i[2];
 return {.47+.06*h-.025*s,.78+.02*h-.035*s,.105+.046*b+.02*s+.008*std::sin(pi*b)*s,
         .075+.03*b+.015*s,.065+.023*s+.004*(1-h),.025+.024*b+.005*s+.003*b*h};
}
struct Part {std::uint16_t joint=0;characters::Vec3 local_offset{},scale{};};
struct SkinInfluence {std::uint16_t joint=0;float weight=0;};
struct Asset{
 bool ok=false;characters::Skeleton skeleton;characters::Skin skin;Mesh unit_mesh;
 mtb::memory::CreativeBuffer<Part> parts;Evidence evidence;Proportions proportions{};
 // Lazy rest-pose binding for the existing instanced proxies, not a second
 // mesh bank. Adjacent joints get a smooth compact-support influence.
 std::array<SkinInfluence,4> skin_weights(unsigned part,unsigned vertex,unsigned lod=0)const{
  std::array<SkinInfluence,4> out{};
  if(!ok||part>=parts.size()||lod>=3||vertex>=unit_mesh.lod[lod].vertices.size())return out;
  const auto& p=parts[part];const auto& mesh=unit_mesh.lod[lod];const auto& bones=skeleton.bones();
  if(p.joint>=bones.size())return out;
  const auto v=mesh.vertices[vertex];
  const V3 pos{p.local_offset.x+v[0]*p.scale.x,p.local_offset.y+v[1]*p.scale.y,p.local_offset.z+v[2]*p.scale.z};
  out[0]={p.joint,1};unsigned n=1;
  const auto insert=[&](unsigned id,V3 offset,double radius){
   if(n>=out.size()||id>=bones.size()||radius<=0)return;
   double t=std::clamp(1-std::sqrt(dot(sub(pos,offset),sub(pos,offset)))/radius,0.,1.);
   const double w=smooth(t);if(w>0)out[n++]={static_cast<std::uint16_t>(id),static_cast<float>(w)};
  };
  // Rest-pose translations only. Parent influence is centered on the joint
  // connecting this part to its parent; children at their local joint origins.
  const double radius=1.25*(std::max)({double(p.scale.x),double(p.scale.y),double(p.scale.z)});
  if(bones[p.joint].parent>=0)insert(static_cast<unsigned>(bones[p.joint].parent),{0,0,0},radius);
  for(unsigned i=p.joint+1;i<bones.size();++i)if(bones[i].parent==p.joint){
   const auto t=bones[i].translation;insert(i,{t.x,t.y,t.z},radius);
  }
  float total=0;for(auto a:out)total+=a.weight;for(auto& a:out)a.weight/=total;return out;
 }
};
inline Asset generate(const Input& i,unsigned rings,unsigned segments,Mode mode,const decltype(scales)& ws=scales,const decltype(coefficients)& wq=coefficients){
 if(!std::all_of(i.begin(),i.end(),valid)||!generators::valid_mode(mode)||rings<24||rings>48||
    segments<32||segments>64||rings%4||segments%4)return {};
 Asset out;const auto exact=reference(i);out.proportions=exact;
 if(mode==Mode::VerifiedStudent){const auto candidates=dispatch::rows<6>(basis(i),ws,wq);for(unsigned k=0;k<6;++k){
  const double z=candidates[k];
  const double e=std::abs(z-exact[k]);if(std::isfinite(e)&&e<=.001){
   const auto target=exact[k];out.proportions[k]=reconcile_control(z,target,false);++out.evidence.student_samples;out.evidence.max_accepted_error=(std::max)(out.evidence.max_accepted_error,control_error(out.proportions[k],target));
  }else ++out.evidence.native_samples;
 }}else out.evidence.native_samples=6;
 const double H=1.4+.8*i[0],hip=out.proportions[0]*H,shoulder=out.proportions[1]*H,
 sw=out.proportions[2]*H,pw=out.proportions[3]*H,head=out.proportions[4]*H,limb=out.proportions[5]*H;
 const auto v=[](double x,double y,double z){return characters::Vec3{float(x),float(y),float(z)};};
 std::vector<characters::Bone> bones;
 const auto bone=[&](const std::string& name,int parent,characters::Vec3 loc){
  const auto id=static_cast<std::uint16_t>(bones.size());characters::Bone b;b.name=name;b.parent=parent;b.translation=loc;bones.push_back(b);return id;
 };
 const auto part=[&](std::uint16_t j,characters::Vec3 offset,characters::Vec3 scale){
  out.parts.push_back({j,offset,scale});out.skin.joints.push_back(j);
 };
 auto root=bone("pelvis",-1,v(0,hip,0));part(root,v(0,0,0),v(pw,.075*H,pw*.75));
 auto spine=bone("spine",root,v(0,.12*H,0));
 auto chest=bone("chest",spine,v(0,shoulder-hip-.12*H,0));
 part(chest,v(0,-(shoulder-hip)*.45,0),v(sw,(shoulder-hip)*.55,pw*.75));
 auto neck=bone("neck",chest,v(0,.035*H,0));part(neck,v(0,.015*H,0),v(limb*.65,.045*H,limb*.65));
 auto skull=bone("head",neck,v(0,head*.85,0));part(skull,v(0,0,0),v(head*.85,head,head*.82));
 for(int sign:{-1,1}){
  const std::string side=sign<0?"L_":"R_";
  const double upper=.16*H,fore=.145*H,thigh=.50*hip,shin=.42*hip;
  auto arm=bone(side+"upper_arm",chest,v(sign*sw,0,0));part(arm,v(sign*upper*.5,0,0),v(upper*.56,limb,limb));
  auto elbow=bone(side+"forearm",arm,v(sign*upper,0,0));part(elbow,v(sign*fore*.5,0,0),v(fore*.56,limb*.78,limb*.78));
  auto hand=bone(side+"hand",elbow,v(sign*fore,0,0));part(hand,v(sign*.025*H,0,0),v(.045*H,limb*.7,limb*.65));
  auto leg=bone(side+"thigh",root,v(sign*pw*.70,0,0));part(leg,v(0,-thigh*.5,0),v(limb*1.20,thigh*.56,limb*1.25));
  auto knee=bone(side+"shin",leg,v(0,-thigh,0));part(knee,v(0,-shin*.5,0),v(limb*.86,shin*.56,limb*.90));
  auto foot=bone(side+"foot",knee,v(0,-shin,0));part(foot,v(0,-.022*H,.035*H),v(limb*.88,.032*H,.075*H));
 }
 if(!out.skeleton.assign(std::move(bones))||!out.skeleton.valid_skin(out.skin))return {};
 // Unit sphere generated once; all rigid parts instance this same 3-level mesh.
 for(unsigned k=0;k<3;++k){out.unit_mesh.lod[k]=mesh_lod_parametric(rings>>k,segments>>k,
     [](double x,double y,double z)->V3{return {x,y,z};},true);
  if(out.unit_mesh.lod[k].indices.empty())return {};
 }
 out.unit_mesh.ok=true;out.ok=true;return out;
}
}
