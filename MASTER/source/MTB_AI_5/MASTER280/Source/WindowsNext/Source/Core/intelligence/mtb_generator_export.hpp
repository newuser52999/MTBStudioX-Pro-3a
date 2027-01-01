// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#pragma once
#include "mtb_generator_runtime.hpp"
#include "mtb_preview_formats.hpp"
#include <chrono>
#include <sstream>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <string>
namespace mtb::ai::generators {
namespace g=mtb::ai::generators;
namespace fs=std::filesystem;
inline bool ppm(const fs::path& file,const float* rgb,std::size_t w,std::size_t h){
 std::ofstream out(file,std::ios::binary);out.imbue(std::locale::classic());if(!out)return false;out<<"P6\n"<<w<<" "<<h<<"\n255\n";
 for(std::size_t i=0;i<w*h*3;++i){const auto byte=static_cast<unsigned char>(std::lround(255*std::clamp(rgb[i],0.f,1.f)));out.put(static_cast<char>(byte));}
 out.close();return bool(out);
}
inline bool wave(const fs::path& file,const g::Audio& a){
 std::ofstream out(file,std::ios::binary);if(!out)return false;
 const auto put=[&](std::uint32_t v,unsigned n){for(unsigned i=0;i<n;++i)out.put(static_cast<char>((v>>(8*i))&255));};
 const auto bytes=static_cast<std::uint32_t>(a.mono_pcm.size()*2);
 out.write("RIFF",4);put(36+bytes,4);out.write("WAVEfmt ",8);put(16,4);put(1,2);put(1,2);put(a.sample_rate,4);put(a.sample_rate*2,4);put(2,2);put(16,2);out.write("data",4);put(bytes,4);
 for(auto v:a.mono_pcm)put(static_cast<std::uint16_t>(v),2);
 out.close();return bool(out);
}
// Called only for a freshly created directory. Hold one model snapshot across all five assets.
inline bool render_set(const Bank& bank,const fs::path& dir,double style,std::uint64_t seed,bool defaults){
 const auto S=g::Mode::VerifiedStudent;
 const auto im=image(bank,128,128,style,.8,S);
 const auto v=video(bank,96,80,16,24,style,.9,S);
 const auto stage=g::stage(bank,64,48,defaults?.54:style,.65,S);
 const auto audio=g::audio(bank,g::Effect::Whoosh,24000,.8,.85,defaults?.52:style,seed,S);
 const auto mesh=g::mesh(bank,24,40,defaults?.65:style,S);
 if(!im.ok||!v.ok||!stage.ok||!audio.ok||!mesh.ok)return false;
 // The last source frame closes the loop. Avoid a repeated frame in playback.
 if(!formats::bmp(dir/"image.bmp",im.rgb.data(),im.width,im.height)||
    !formats::avi(dir/"video.avi",v.rgb.data(),v.width,v.height,v.frames-1,v.fps))return false;
 for(auto which:{Effect::Impact,Effect::Wind}){
  const auto a=g::audio(bank,which,24000,.8,.85,style,seed,S);
  if(!a.ok||!wave(dir/(which==Effect::Impact?"impact.wav":"wind.wav"),a))return false;
 }
 if(!ppm(dir/"image.ppm",im.rgb.data(),im.width,im.height))return false;
 for(std::size_t i=0;i<v.frames;++i){
  const auto name="video-"+std::to_string(100+i)+".ppm";
  if(!ppm(dir/name,v.rgb.data()+i*v.width*v.height*3,v.width,v.height))return false;
 }
 std::vector<float> map(stage.terrain.size()*3);
 for(std::size_t i=0;i<stage.terrain.size();++i){const float h=stage.terrain[i];map[i*3]=.18f+.45f*h;map[i*3+1]=.20f+.6f*h;map[i*3+2]=.14f+.27f*h;}
 for(auto i:stage.route){map[i*3]=.98f;map[i*3+1]=.71f;map[i*3+2]=.16f;}
 if(!formats::bmp(dir/"stage-route.bmp",map.data(),stage.width,stage.height)||!ppm(dir/"stage-route.ppm",map.data(),stage.width,stage.height)||!wave(dir/"original-whoosh.wav",audio))return false;
 std::ofstream csv(dir/"stage-height.csv");csv.imbue(std::locale::classic());csv<<std::setprecision(9);
 for(std::size_t y=0;y<stage.height;++y){for(std::size_t x=0;x<stage.width;++x)csv<<(x?",":"")<<stage.terrain[y*stage.width+x];csv<<"\n";}csv.close();
 std::ofstream obj(dir/"original-mesh.obj");obj.imbue(std::locale::classic());obj<<std::setprecision(9);
 obj<<"# MTB original verified-student radial mesh preview\n";
 for(const auto& p:mesh.vertices)obj<<"v "<<p[0]<<" "<<p[1]<<" "<<p[2]<<"\n";
 for(const auto& n:mesh.normals)obj<<"vn "<<n[0]<<" "<<n[1]<<" "<<n[2]<<"\n";
 for(std::size_t i=0;i<mesh.triangles.size();i+=3){obj<<"f";for(unsigned j=0;j<3;++j){const auto k=mesh.triangles[i+j]+1;obj<<" "<<k<<"//"<<k;}obj<<"\n";}
 obj.close();if(!obj||!csv)return false;
 std::ofstream info(dir/"parameters.txt");
 info.imbue(std::locale::classic());
 info<<std::setprecision(17)<<"Style "<<style<<"\nDefault preset "<<defaults<<"\nAudio seed "<<seed<<"\n";
 std::size_t learned=0,exact=0;
 for(auto e:{im.evidence,v.evidence,stage.evidence,audio.evidence,mesh.evidence}){
  learned+=e.student_samples;exact+=e.native_samples;
 }
 info<<"Verified learned samples in five primary previews "<<learned<<"\nNative fallback samples "<<exact<<"\n";
 info.close();return bool(info);
}
inline Command user_command(Runtime& core,const std::string& text,const fs::path& root){
 if(text=="/mtb-generators export"||text.rfind("/mtb-generators export ",0)==0){
  const bool defaults=text=="/mtb-generators export";
  double style=.72;std::uint64_t seed=42;
  if(!defaults){
   std::istringstream args(text.substr(std::string_view("/mtb-generators export ").size()));args.imbue(std::locale::classic());
   std::string tail;long long number=-1;
   if(!(args>>style>>number)||!normalized(style)||number<0||number>2147483647||(args>>tail))
     return {false,"Use /mtb-generators export or /mtb-generators export STYLE SEED. Style 0 to 1, integer seed 0 to 2147483647."};
   seed=static_cast<std::uint64_t>(number);
  }
  if(root.empty())return {false,"No writable local AI directory. Use ASK-MTB.cmd in a writable folder."};
  try{
   const auto parent=root/"MTB-Generated";
   std::error_code ec;
   if(!fs::is_directory(root)||fs::is_symlink(parent))return {false,"Use a local folder with a regular MTB-Generated subdirectory."};
   fs::create_directory(parent,ec);
   if(ec||!fs::is_directory(parent))return {false,"Cannot create the MTB-Generated directory."};
   const auto stamp=std::chrono::system_clock::now().time_since_epoch().count();
   for(int i=0;i<32;++i){
    const auto dst=parent/("Set-"+std::to_string(stamp)+"-"+std::to_string(i));
    if(!fs::create_directory(dst,ec)){
     if(ec)break;
     continue;
    }
    if(!render_set(core.snapshot(),dst,style,seed,defaults))
      return {false,"Incomplete preview export. Check local disk space and permissions."};
    const auto path=fs::absolute(dst).lexically_normal().u8string();
    return {true,"Saved image, video, stage route, three original sound effects and OBJ mesh in "+
      std::string(path.begin(),path.end())};
   }
  }catch(const std::exception&){return {false,"Cannot export previews to this local directory."};}
  return {false,"Could not create a new local preview folder."};
 }
 return core.command(text);
}
} // namespace mtb::ai::generators
