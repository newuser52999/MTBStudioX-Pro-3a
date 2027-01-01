// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#pragma once
#include "../mtb_shared_pool.hpp"
#include "mtb_creative_runtime.hpp"
#include "mtb_preview_formats.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>

namespace mtb::ai::creative {
namespace c=mtb::ai::creative;namespace fs=std::filesystem;
namespace export_detail {
inline bool ppm(const fs::path& path,const mtb::memory::CreativeBuffer<float>& a,std::size_t w,std::size_t h,bool gamma=false,bool signedNormal=false){
 if(!w||!h||a.size()/3/w!=h||a.size()%3||a.size()/3%w)return false;
 for(float v:a)if(!std::isfinite(v))return false;
 std::ofstream o(path,std::ios::binary);if(!o)return false;o<<"P6\n"<<w<<" "<<h<<"\n255\n";
 using generators::formats::InputColor;
 const auto color=gamma?InputColor::Linear:InputColor::Encoded;
 for(float v:a)o.put(static_cast<char>(generators::formats::display_byte(std::clamp(signedNormal?.5+.5*double(v):double(v),0.,1.),color)));
 o.close();return bool(o);
}
inline bool pgm(const fs::path& path,const mtb::memory::CreativeBuffer<float>& a,std::size_t w,std::size_t h){
 if(a.size()!=w*h)return false;std::ofstream o(path,std::ios::binary);if(!o)return false;o<<"P5\n"<<w<<" "<<h<<"\n255\n";
 for(float v:a)o.put(static_cast<char>(std::lround(255*std::clamp(v,0.f,1.f))));o.close();return bool(o);
}
inline bool wav(const fs::path& path,const c::Sound& s){
 std::ofstream o(path,std::ios::binary);if(!o)return false;
 const auto put=[&](std::uint32_t u,unsigned n){for(unsigned i=0;i<n;++i)o.put(static_cast<char>((u>>(8*i))&255));};
 const auto bytes=static_cast<std::uint32_t>(s.stereo_pcm.size()*2);
 o.write("RIFF",4);put(36+bytes,4);o.write("WAVEfmt ",8);put(16,4);put(1,2);put(2,2);put(s.rate,4);put(s.rate*4,4);put(4,2);put(16,2);o.write("data",4);put(bytes,4);
 for(auto q:s.stereo_pcm)put(static_cast<std::uint16_t>(q),2);o.close();return bool(o);
}
inline bool obj(const fs::path& path,const c::MeshLod& l,bool textured=false){
 std::ofstream o(path);o.imbue(std::locale::classic());o<<std::setprecision(9);
 if(textured)o<<"mtllib asset.mtl\nusemtl MTB_Surface\n";
 for(const auto& p:l.vertices)o<<"v "<<p[0]<<' '<<p[1]<<' '<<p[2]<<'\n';
 for(const auto& n:l.normals)o<<"vn "<<n[0]<<' '<<n[1]<<' '<<n[2]<<'\n';
 for(const auto& uv:l.corner_uv)o<<"vt "<<uv[0]<<' '<<uv[1]<<'\n';
 for(std::size_t i=0;i<l.indices.size();i+=3){o<<"f";for(unsigned j=0;j<3;++j){auto v=l.indices[i+j]+1;o<<' '<<v<<'/';if(!l.corner_uv.empty())o<<i+j+1;o<<'/'<<v;}o<<'\n';}
 o.close();return bool(o);
}

inline bool surface_files(const fs::path& dir,const character_v1::Surface& surface){
 if(!surface.ok||surface.geometry.vertices.size()!=surface.weights.size()||!obj(dir/"character-surface.obj",surface.geometry))return false;
 std::ofstream bind(dir/"skin-weights.csv"),rig(dir/"rest-skeleton.csv");bind.imbue(std::locale::classic());rig.imbue(std::locale::classic());
 bind<<std::setprecision(9)<<"vertex,joint0,weight0,joint1,weight1,joint2,weight2,joint3,weight3\n";
 for(unsigned i=0;i<surface.weights.size();++i){bind<<i;for(auto a:surface.weights[i])bind<<','<<a.joint<<','<<a.weight;bind<<'\n';}
 rig<<std::setprecision(9)<<"joint,name,parent,tx,ty,tz\n";unsigned i=0;
 for(auto& bone:surface.skeleton.bones())rig<<i++<<','<<bone.name<<','<<bone.parent<<','<<bone.translation.x<<','<<bone.translation.y<<','<<bone.translation.z<<'\n';
 bind.close();rig.close();return bool(bind)&&bool(rig);
}
inline bool material_files(const fs::path& dir,const std::string& stem,const Material& m){
 if(!m.ok)return false;

  if(!ppm(dir/(stem+"-base.ppm"),m.base_color,m.width,m.height,true)||!ppm(dir/(stem+"-normal.ppm"),m.normal,m.width,m.height,false,true)||
     !pgm(dir/(stem+"-roughness.pgm"),m.roughness,m.width,m.height)||!pgm(dir/(stem+"-height.pgm"),m.height_map,m.width,m.height)||
     !pgm(dir/(stem+"-ao.pgm"),m.occlusion,m.width,m.height)||!pgm(dir/(stem+"-metallic.pgm"),m.metallic,m.width,m.height))return false;
 return true;
}
inline bool video_files(const fs::path& dir,const Cinematic& v){
 if(!v.ok)return false;
 for(std::size_t i=0;i<v.frames;++i){const auto n=v.width*v.height;mtb::memory::CreativeBuffer<float> frame(v.rgb.begin()+i*n*3,v.rgb.begin()+(i+1)*n*3);
  if(!ppm(dir/("cinematic-"+std::to_string(100+i)+".ppm"),frame,v.width,v.height,true))return false;}
 if(!pgm(dir/"cinematic-depth.pgm",mtb::memory::CreativeBuffer<float>(v.depth.begin(),v.depth.begin()+v.width*v.height),v.width,v.height))return false;
 return generators::formats::avi(dir/"cinematic.avi",v.rgb.data(),v.width,v.height,v.frames-1,v.fps,generators::formats::InputColor::Linear);
}
inline bool stage_files(const fs::path& dir,const Stage& st){
 if(!st.ok)return false;
 mtb::memory::CreativeBuffer<float> map(st.walkable.size()*3);
 for(std::size_t i=0;i<st.walkable.size();++i){map[i*3]=st.prop[i]?.55f:(st.walkable[i]?.20f:.03f);map[i*3+1]=st.clearance[i]?.34f:(st.walkable[i]?.21f:.03f);map[i*3+2]=st.walkable[i]?.27f:.03f;}
 // Ground relief and wall contact shading leave navigation markers unchanged.
 if(st.floor.size()!=st.walkable.size()||st.width*st.height!=st.floor.size())return false;
 for(std::size_t y=1;y+1<st.height;++y)for(std::size_t x=1;x+1<st.width;++x){
  const auto i=y*st.width+x;
  if(!st.walkable[i])continue;
  // Smooth transverse noise with a normalized Sobel gradient.
  const auto w=st.width;
  const std::array<double,6> slope_terms{double(st.floor[i+1]),-double(st.floor[i-1]),double(st.floor[i+w]),-double(st.floor[i-w]),double(st.floor[i+w+1]),-double(st.floor[i-w-1])};
  const double slope=.5*h30::sum(slope_terms);if(!std::isfinite(slope))return false;
  const unsigned walls=!st.walkable[i-1]+!st.walkable[i+1]+!st.walkable[i-st.width]+!st.walkable[i+st.width];
  const float light=float(std::clamp(1.15+4*slope-.14*walls,.55,1.45));
  for(unsigned k=0;k<3;++k)map[3*i+k]*=light;
 }
 for(auto p:st.via_objective){map[3*p]=.15f;map[3*p+1]=.50f;map[3*p+2]=.92f;}
 for(auto p:st.route){map[3*p]=.98f;map[3*p+1]=.8f;map[3*p+2]=.15f;}
 for(auto p:st.rooms){map[3*p]=.92f;map[3*p+1]=.38f;map[3*p+2]=.16f;}
 if(!ppm(dir/"six-room-stage.ppm",map,st.width,st.height))return false;
 std::ofstream nav(dir/"navigation.obj");nav.imbue(std::locale::classic());
 for(const auto& p:st.nav_vertices)nav<<"v "<<p[0]<<' '<<p[1]<<' '<<p[2]<<'\n';
 for(std::size_t i=0;i<st.nav_indices.size();i+=3)nav<<"f "<<st.nav_indices[i]+1<<' '<<st.nav_indices[i+1]+1<<' '<<st.nav_indices[i+2]+1<<'\n';
 nav.close();return bool(nav);
}
inline bool mesh_files(const fs::path& dir,const std::string& stem,const Mesh& m){
 if(!m.ok)return false;
 const unsigned count=(stem=="original-asset"&&m.lod[1].indices.empty()&&m.lod[2].indices.empty())?1:3;
 for(unsigned l=0;l<count;++l)if(!obj(dir/(stem+"-lod"+std::to_string(l)+".obj"),m.lod[l],stem=="original-asset"))return false;
 return true;
}
inline bool movie_files(const fs::path& dir,const prompt_v1::MoviePlan& movie){
 if(!movie.ok())return false;
 // One complete silent AVI, streamed through the shared writer; no full RGB movie buffer.
 if(!generators::formats::avi_sequence(dir/"movie.avi",movie.width(),movie.height(),movie.frame_count(),movie.fps(),
  [&](const auto& consume){
   return movie.stream([&](const auto&,const Cinematic& clip){return consume(clip.rgb.data(),clip.frames);});
  },generators::formats::InputColor::Linear))return false;
 std::ofstream o(dir/"shot-timeline.csv");o.imbue(std::locale::classic());o<<std::setprecision(17);
 o<<"shot,first_frame,frames,style,orbit\n";
 for(const auto& shot:movie.shots())o<<shot.index<<','<<shot.first_frame<<','<<shot.frames<<','<<shot.style<<','<<shot.orbit<<'\n';
 o.close();return bool(o);
}
inline bool render_prompt(const prompt_v1::Result& result,const fs::path& dir){
 if(!result.ok)return false;
 switch(result.plan.family){
 case prompt_v1::Family::Text3D:{auto* m=std::get_if<Mesh>(&result.product);return m&&mesh_files(dir,"original-mesh",*m);}
 case prompt_v1::Family::Stage:{auto* st=std::get_if<Stage>(&result.product);return st&&stage_files(dir,*st);}
 case prompt_v1::Family::Asset:{auto* a=std::get_if<prompt_v1::AssetPreview>(&result.product);if(!a||!material_files(dir,"asset",a->material))return false;
  std::ofstream mtl(dir/"asset.mtl");
  mtl<<"newmtl MTB_Surface\nKd 1 1 1\nmap_Kd asset-base.ppm\nmap_Pr asset-roughness.pgm\nmap_Pm asset-metallic.pgm\nnorm asset-normal.ppm\n";
  mtl.close();return bool(mtl)&&mesh_files(dir,"original-asset",a->geometry);}
 case prompt_v1::Family::Video:{auto* v=std::get_if<Cinematic>(&result.product);return v&&video_files(dir,*v);}
 case prompt_v1::Family::Movie:{auto* m=std::get_if<prompt_v1::MoviePlan>(&result.product);return m&&movie_files(dir,*m);}
 case prompt_v1::Family::Music:{
  auto* m=std::get_if<prompt_v1::MusicPreview>(&result.product);if(!m||!m->sound.ok||!wav(dir/"original-music.wav",m->sound))return false;
  std::ofstream o(dir/"composition.csv");o.imbue(std::locale::classic());o<<"bpm,"<<m->bpm<<"\nbar_count,"<<m->bars<<"\ntick,ticks,midi\n";
  for(const auto& n:m->notes)o<<n.tick<<','<<n.ticks<<','<<n.midi<<'\n';o.close();return bool(o);
 }
 }
 return false;
}

// One verified bank snapshot supplies all assets in this set.
inline bool render_set(const Bank& bank,const fs::path& dir){
 const auto mode=Mode::VerifiedStudent;
 const std::array<const char*,4> names{"stone","metal","wood","fabric"};
 for(unsigned k=0;k<4;++k){
  auto m=material(bank,static_cast<c::MaterialKind>(k),128,128,.78,113,mode,true);
  if(!material_files(dir,names[k],m))return false;
 }
 auto v=cinematic_quality(bank,144,96,16,24,.55,.88,mode,true);if(!video_files(dir,v))return false;
 auto st=stage(bank,80,64,.85,213,mode,true);if(!stage_files(dir,st))return false;

 const std::array<c::SoundKind,5> sounds{c::SoundKind::MetalHit,c::SoundKind::StoneHit,c::SoundKind::AirSweep,c::SoundKind::WindGust,c::SoundKind::MechanicalRumble};
 const std::array<const char*,5> sound_names{"original-metal-hit.wav","original-stone-hit.wav","original-air-sweep.wav","original-wind-gust.wav","original-mechanical-rumble.wav"};
 for(std::size_t k=0;k<sounds.size();++k){auto s=sound(bank,sounds[k],24000,.65,.82,.78,.25,.3,45,mode);
  if(!s.ok||!wav(dir/sound_names[k],s))return false;}
 const std::array<const char*,3> shapes{"rounded-block","rock","lathe"};
 for(unsigned k=0;k<3;++k){auto m=mesh(bank,static_cast<c::ShapeKind>(k),32,64,.82,74,mode,true);if(!m.ok)return false;
  if(!mesh_files(dir,shapes[k],m))return false;}
 return true;
}
} // namespace export_detail

// Export only from an explicit user request, into a unique local directory.
// A failed or interrupted export remains clearly marked .partial and cannot
// overwrite existing finished assets. No checkpoint changes occur here.
inline Command user_command(Runtime& runtime,const std::string& text,const fs::path& root){
 const bool old_export=text=="/mtb-creative export";
 constexpr std::string_view student_prefix="/mtb-creative generate ",native_prefix="/mtb-creative generate-native ";
 const std::string_view view=text;
 constexpr std::string_view surface_prefix="/mtb-creative character-surface ",pose_prefix="/mtb-creative character-pose ";
 const bool learned=view.rfind(student_prefix,0)==0,native=view.rfind(native_prefix,0)==0,surface=view.rfind(surface_prefix,0)==0,pose=view.rfind(pose_prefix,0)==0;
 if(!old_export&&!learned&&!native&&!surface&&!pose)return runtime.command(text);
 Input proportions{};unsigned resolution=0;double bend=0;
 if(surface||pose){std::istringstream in(text.substr(pose?pose_prefix.size():surface_prefix.size()));in.imbue(std::locale::classic());std::string extra;
  if(text.size()>128||!(in>>proportions[0]>>proportions[1]>>proportions[2]>>resolution)||(pose&&(!(in>>bend)||!valid(bend)))||(in>>extra)||
   !std::all_of(proportions.begin(),proportions.end(),valid)||resolution<40||resolution>96)
   return {false,"Use character-surface HEIGHT BUILD STYLE RESOLUTION or character-pose HEIGHT BUILD STYLE RESOLUTION BEND (0..1 controls, 40..96 grid)."};
 }
 prompt_v1::Family family=prompt_v1::Family::Text3D;std::string_view brief;
 const auto mode=native?Mode::Native:Mode::VerifiedStudent;
 std::uint64_t seed=14695981039346656037ull;
 if(!old_export&&!surface&&!pose){
  if(text.size()>256)return {false,"MTB prompt too long."};
  auto rest=view.substr(learned?student_prefix.size():native_prefix.size());
  const auto split=rest.find(' ');
  if(split==std::string_view::npos||!prompt_v1::family_from(rest.substr(0,split),family))
   return {false,"Use /mtb-creative six-status for the supported families."};
  brief=rest.substr(split+1);
  if(!prompt_v1::recipe(family,brief,mode).ok)return {false,"Unsupported or conflicting recipe. See /mtb-creative six-status."};
  for(const unsigned char ch:rest){seed^=ch;seed*=1099511628211ull;} // original deterministic prompt seed
 }
 if(root.empty())return {false,"No writable local AI directory."};
 try{
  const auto base=fs::absolute(root).lexically_normal();
  if(!weights::safe_path(base))return {false,"Unsafe local export directory."};
  std::error_code ec;
  fs::create_directories(base,ec);
  if(ec||!weights::safe_path(base)||weights::kind(base)!=weights::Kind::folder)
   return {false,"Cannot create local AI directory."};
  const auto parent=base/"MTB-Creative";
  if(weights::kind(parent)!=weights::Kind::missing&&weights::kind(parent)!=weights::Kind::folder)
   return {false,"Unsafe MTB-Creative output directory."};
  fs::create_directory(parent,ec);
  if(ec||!weights::safe_path(parent)||weights::kind(parent)!=weights::Kind::folder)
   return {false,"Cannot create MTB-Creative output directory."};
  const auto stamp=std::chrono::system_clock::now().time_since_epoch().count();
  for(unsigned i=0;i<32;++i){
   const auto final=parent/("Set-"+std::to_string(stamp)+"-"+std::to_string(i));
   auto partial=final;partial+=".partial";
   if(weights::kind(final)!=weights::Kind::missing)continue;
   if(!fs::create_directory(partial,ec)){if(ec)break;continue;}
   bool rendered=false;
   if(old_export)rendered=export_detail::render_set(runtime.snapshot(),partial);
   else if(surface)rendered=export_detail::surface_files(partial,runtime.character_surface_preview(proportions,resolution,mode));
   else if(pose){const auto v=runtime.character_pose_preview(proportions,resolution,bend,mode);rendered=v.ok&&export_detail::obj(partial/"character-posed.obj",v.geometry);}
   else {auto result=runtime.prompt_preview(family,brief,seed,mode);rendered=export_detail::render_prompt(result,partial);}
   if(!rendered)return {false,"Incomplete Creative export; check local storage. Partial files retained."};
   if(weights::kind(final)!=weights::Kind::missing)
    return {false,"Creative export name collision; partial files retained."};
   fs::rename(partial,final,ec);
   if(ec)return {false,"Could not finish Creative export; partial files retained."};
   const auto path=final.u8string();
   if(pose)return {true,"Saved MTB posed character OBJ in "+std::string(path.begin(),path.end())};
   if(surface)return {true,"Saved MTB continuous character, normals and rest-skin CSV in "+std::string(path.begin(),path.end())};
   if(!old_export)return {true,"Saved MTB "+std::string(prompt_v1::family_names[static_cast<unsigned>(family)])+" original bounded preview in "+std::string(path.begin(),path.end())};
   return {true,"Saved Creative V2 PBR maps, cinematic AVI/depth/frames, stage/navigation, 5 original stereo sound effects and 9 LOD meshes in "+std::string(path.begin(),path.end())};
  }
 }catch(const std::exception&){return {false,"Cannot export Creative previews to this local directory."};}
 return {false,"Could not create a new Creative output folder."};
}
} // namespace mtb::ai::creative
