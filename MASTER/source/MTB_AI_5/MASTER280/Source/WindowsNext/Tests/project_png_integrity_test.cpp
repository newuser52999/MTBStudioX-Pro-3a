#include "../Source/Core/hybrid_engine.hpp"
#include <chrono>
#include <cstdio>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <thread>
using namespace mtb;
using namespace mtb::sim_make;
namespace fs=std::filesystem;
using Bytes=std::vector<std::uint8_t>;
static Bytes read_bytes(const fs::path& file){
 std::ifstream in(file,std::ios::binary);
 return {(std::istreambuf_iterator<char>(in)),{}};
}
static void write_bytes(const fs::path& file,const Bytes& bytes){
 std::ofstream out(file,std::ios::binary);
 out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
 out.close();
 if(!out)throw std::runtime_error("write failed");
}
int main(){
 // Two distinct valid 1x1 RGBA PNGs. A replacement can be decodable and still be wrong.
 const Bytes png={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,1,8,6,0,0,0,31,21,196,137,0,0,0,13,73,68,65,84,120,156,99,224,117,216,248,31,0,3,90,1,254,207,92,22,215,0,0,0,0,73,69,78,68,174,66,96,130};
 const Bytes other={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,1,8,6,0,0,0,31,21,196,137,0,0,0,13,73,68,65,84,120,156,99,224,115,216,248,31,0,3,94,1,255,204,72,247,23,0,0,0,0,73,69,78,68,174,66,96,130};
 const auto root=fs::temp_directory_path()/("mtb_png_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 if(!fs::create_directory(root))return 1;
 struct Cleanup{fs::path dir;~Cleanup(){std::error_code ec;fs::remove_all(dir,ec);}} cleanup{root};
 const auto original=root/"original",copy=root/"copy",backup=root/"backup";
 const std::string name="Assets/import_1.png";
 for(const auto& dir:{original,copy,backup})fs::create_directories(dir/"Assets");
 const auto input=root/"source.png";
 write_bytes(input,png);
 auto h=std::make_unique<hybrid::HybridEngine>();
 ProjectSetup setup;setup.project_name="PNG round trip";setup.engine=EngineId::Fighting;setup.physics=stage::PhysicsProvider::MTBX;
 if(!h->create_project(setup))return 2;
 h->set_project_asset_root(original);
 auto& session=h->project();
 auto& pipeline=h->asset_imports();
 // Mirror the browser's copy and decimal FNV-1a result after image validation.
 AssetRecord pending{1,setup.engine,AssetKind::Background,"Import 1",name,"",AssetState::Pending};
 if(!pipeline.start(session,pending,[input,destination=original/name](){
  auto bytes=read_bytes(input);
  std::uint64_t hash=14695981039346656037ull;
  for(auto byte:bytes){hash^=byte;hash*=1099511628211ull;}
  if(!fs::copy_file(input,destination))throw std::runtime_error("copy failed");
  return hybrid::DecodedAsset<Bytes>{std::move(bytes),"fnv1a64:"+std::to_string(hash)};
 }))return 3;
 hybrid::AssetImportCompletion<Bytes> result;
 const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
 while(!pipeline.poll(result)){
  if(std::chrono::steady_clock::now()>=deadline)return 4;
  std::this_thread::sleep_for(std::chrono::milliseconds(1));
 }
 if(result.state!=AssetState::Imported||!result.image||*result.image!=png||
    result.content_hash!="fnv1a64:3936422418215646223")return 5;
 if(!session.media_timeline().add({1,1,1,MediaClipKind::Image,0,0,1000,{}},session.assets()))return 6;
 hybrid::ProjectIntegrityReport report;
 const bool valid=h->validate_project_integrity(report);
 const bool mismatch=report.issues.size()==1&&report.issues[0].status==hybrid::AssetIntegrityStatus::HashMismatch;
 const bool saved=h->save_project_file(original/"first.mtb");
 const bool moved=h->save_project_file(copy/"copy.mtb");
 auto loaded=std::make_unique<hybrid::HybridEngine>();
 const bool local=loaded->load_project_file(original/"first.mtb");
 fs::rename(original,root/"offline");
 const bool reopened=loaded->load_project_file(copy/"copy.mtb");
 std::printf("stored=%s valid=%d hash_mismatch=%d saved=%d local_reopen=%d save_as=%d moved_reopen=%d identical=%d\n",
  result.content_hash.c_str(),valid,mismatch,saved,local,moved,reopened,read_bytes(copy/name)==png);
 if(!valid||mismatch||!saved||!moved||!local||!reopened||read_bytes(copy/name)!=png)return 7;
 std::string magic;unsigned version=0;
 std::ifstream(copy/"copy.mtb")>>magic>>version;
 if(magic!="MTBHYBRID"||version!=9||!loaded->project().media_timeline().find(1))return 8;
 const auto* asset=loaded->project().assets().find(1);
 if(!asset||asset->content_hash!=result.content_hash)return 9;
 auto record=*asset;
 const std::string actual="fnv1a64:36a0fb5553a0b40f";
 if(!audio::matches_project_hash(record,actual))return 10;
 record.content_hash=actual;
 if(!audio::matches_project_hash(record,actual))return 11;
 record.content_hash=result.content_hash;
 record.relative_source="Assets/Renamed.PnG";
 if(!audio::matches_project_hash(record,actual))return 12;
 for(const char* path:{"asset","asset.png.extra","asset.mp4","asset.wav","asset.flac","assetpng"}){
  record.relative_source=path;
  if(audio::matches_project_hash(record,actual))return 13;
 }
 record.relative_source=name;record.kind=AssetKind::Audio;
 if(audio::matches_project_hash(record,actual))return 14;
 record.kind=AssetKind::Background;
 for(auto wrong:{"fnv1a64:03936422418215646223","fnv1a64:+3936422418215646223","fnv1a64:3936422418215646223 ","fnv1a64:18446744073709551616"}){
  record.content_hash=wrong;
  if(audio::matches_project_hash(record,actual))return 15;
 }
 record.content_hash=result.content_hash;
 if(audio::matches_project_hash(record,actual+"0")||audio::matches_project_hash(record,actual.substr(0,23)+"x"))return 16;
 write_bytes(copy/name,other);
 if(loaded->load_project_file(copy/"copy.mtb")||!loaded->project().open()||
    loaded->validate_project_integrity(report)||report.issues.size()!=1||
    report.issues[0].status!=hybrid::AssetIntegrityStatus::HashMismatch)return 17;
 fs::remove(copy/name);
 hybrid::MissingAssetRecoveryReport recovery;
 write_bytes(backup/name,other);
 if(loaded->recover_missing_assets({backup},recovery)||fs::exists(copy/name))return 18;
 write_bytes(backup/name,png);
 if(!loaded->recover_missing_assets({backup},recovery)||recovery.recovered_asset_ids!=std::vector<std::uint64_t>{1}||
    read_bytes(copy/name)!=png||!loaded->load_project_file(copy/"copy.mtb"))return 19;
 std::puts("PASS V9 image clip, relocation, damaged replacement rejection and exact recovery");
}
