#pragma once
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>
#include <system_error>
namespace mtb::clone {
namespace fs = std::filesystem;
enum class AssetKind { model, texture, video, audio, animation, code, project, archive, unknown };
inline AssetKind classify(const fs::path& p) {
 auto e=p.extension().string();
 for(auto& c:e) if(c>='A' && c<='Z') c=static_cast<char>(c-'A'+'a');
 if(e==".obj"||e==".fbx"||e==".gltf"||e==".glb"||e==".stl") return AssetKind::model;
 if(e==".png"||e==".jpg"||e==".jpeg"||e==".dds"||e==".tga") return AssetKind::texture;
 if(e==".mp4"||e==".mkv"||e==".mov"||e==".webm") return AssetKind::video;
 if(e==".wav"||e==".ogg"||e==".mp3"||e==".flac") return AssetKind::audio;
 if(e==".anim"||e==".bvh") return AssetKind::animation;
 if(e==".cpp"||e==".hpp"||e==".h"||e==".cs"||e==".lua"||e==".py") return AssetKind::code;
 if(e==".mtb"||e==".uproject"||e==".blend") return AssetKind::project;
 if(e==".zip"||e==".pak"||e==".7z") return AssetKind::archive;
 return AssetKind::unknown;
}
struct ImportEntry { fs::path relative; AssetKind kind; std::uintmax_t bytes; };
struct ImportScan { std::vector<ImportEntry> entries; std::error_code error; bool truncated=false; };
inline ImportScan scan_directory(const fs::path& root, std::size_t limit=10000) {
 ImportScan out; std::error_code ec;
 auto status=fs::symlink_status(root,ec);
 if(ec||!fs::is_directory(status)) {out.error=ec?ec:std::make_error_code(std::errc::not_a_directory);return out;}
 fs::recursive_directory_iterator it(root,ec), end;
 std::size_t visited=0;
 while(!ec && it!=end) {
  if(visited==limit){out.truncated=true;break;} ++visited;
  auto s=it->symlink_status(ec); if(ec) break;
  if(fs::is_symlink(s)) it.disable_recursion_pending();
  else if(fs::is_regular_file(s)) {
   auto bytes=it->file_size(ec); if(ec) break;
   out.entries.push_back({it->path().lexically_relative(root),classify(it->path()),bytes});
  }
  it.increment(ec);
 }
 out.error=ec;
 std::sort(out.entries.begin(),out.entries.end(),[](const auto& a,const auto& b){return a.relative<b.relative;});
 return out;
}
}
