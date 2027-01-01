#pragma once
#include "modes.hpp"
namespace mtb::asset_core::modes {
// Existing project thread owns catalogue and project directory throughout.
inline constexpr std::array<const char*,10> files{
    "original-asset-lod0.obj","original-asset-lod1.obj","original-asset-lod2.obj",
    "asset.mtl","asset-base.ppm","asset-normal.ppm","asset-metallic.pgm",
    "asset-roughness.pgm","asset-ao.pgm","asset-height.pgm"
};
// Optional category artifacts share the same staging transaction and content ID.
inline constexpr std::array<const char*,4> extras{"category.mtb","sprite.bmp","motion.csv","effect.wav"};
inline constexpr std::array<const char*,4> surface_names{"base","normal","orm","height"};
inline std::string surface_path(unsigned channel,unsigned level){
    return std::string(surface_names.at(channel))+(level?"-mip"+std::to_string(level):"")+".png";
}
inline void cleanup_staged(const fs::path& folder){
    std::error_code ec;
    for(auto f:files)fs::remove(folder/f,ec);
    for(auto f:extras)fs::remove(folder/f,ec);
    fs::remove(folder/"model.glb",ec);
    if(fs::exists(folder/"material.mtb",ec)){
        for(unsigned l=0;l<=12;l++)for(unsigned k=0;k<4;k++)fs::remove(folder/surface_path(k,l),ec);
        fs::remove(folder/"material.mtb",ec);
    }
    fs::remove(folder,ec);
}
inline Bytes read_piece(const fs::path& path,Id limit=(16u<<20)){
    require(fs::is_regular_file(fs::symlink_status(path)),"asset file missing");
    auto n=fs::file_size(path);require(n&&n<=limit,"asset size");
    Bytes b(n);std::ifstream f(path,std::ios::binary);
    require(bool(f.read(reinterpret_cast<char*>(b.data()),n)),"asset read");
    return b;
}
inline std::string manifest(const fs::path& folder){
    require(fs::is_directory(fs::symlink_status(folder)),"asset folder");
    std::string result;
    if(fs::symlink_status(folder/"material.mtb").type()!=fs::file_type::not_found){
        auto data=read_piece(folder/"material.mtb",4096);
        std::istringstream header(std::string(data.begin(),data.end()));
        std::string magic;unsigned version,w,count;
        require(bool(header>>magic>>version>>w>>count)&&magic=="MTB_SURFACE"&&version==1&&
            w>=64&&w<=4096&&std::has_single_bit(w)&&(count==1||count==std::bit_width(w)),"material header");
        require(std::distance(fs::directory_iterator(folder),fs::directory_iterator{})==1+4*count,"material files");
        result="material.mtb "+std::to_string(data.size())+" "+std::to_string(fingerprint(data))+"\n";
        for(unsigned l=0;l<count;l++)for(unsigned k=0;k<4;k++){
            auto file=surface_path(k,l);
            auto content=read_piece(folder/file,64u<<20);
            result+=file+" "+std::to_string(content.size())+" "+std::to_string(fingerprint(content))+"\n";
        }
        return result;
    }
    if(fs::symlink_status(folder/"model.glb").type()!=fs::file_type::not_found){
        auto data=read_piece(folder/"model.glb");
        require(geometry::glb_container_valid(data)&&std::distance(fs::directory_iterator(folder),fs::directory_iterator{})==1,
                "unexpected model package");
        return "model.glb "+std::to_string(data.size())+" "+std::to_string(fingerprint(data))+"\n";
    }
    const bool single=fs::symlink_status(folder/files[1]).type()==fs::file_type::not_found;
    require(single==(fs::symlink_status(folder/files[2]).type()==fs::file_type::not_found),"partial LOD set");
    for(auto file:files){
        if(single&&(file==files[1]||file==files[2]))continue;
        auto b=read_piece(folder/file);
        result+=std::string(file)+" "+std::to_string(b.size())+" "+std::to_string(fingerprint(b))+"\n";
    }
    for(auto file:extras){
        if(fs::symlink_status(folder/file).type()==fs::file_type::not_found)continue;
        auto b=read_piece(folder/file);
        result+=std::string(file)+" "+std::to_string(b.size())+" "+std::to_string(fingerprint(b))+"\n";
    }
    return result;
}
inline std::string directory(Id id){return "MTBAsset-"+std::to_string(id);}
inline const char* primary(sm::AssetKind kind){
    using K=sm::AssetKind;
    switch(kind){
    case K::Audio:return "effect.wav";
    case K::Animation:return "motion.csv";
    case K::Image:case K::TileSet:return "sprite.bmp";
    case K::Effect:return "category.mtb";
    default:return files.front();
    }
}
inline void verify_saved(const sm::AssetCatalog& db,const fs::path& root,Id id){
    const auto* r=db.find(id);auto dir=directory(id);
    const bool model=fs::is_regular_file(fs::symlink_status(root/dir/"model.glb"));
    const bool material=fs::is_regular_file(fs::symlink_status(root/dir/"material.mtb"));
    require(r&&r->state==sm::AssetState::Imported&&r->relative_source==dir+"/"+(material?"base.png":model?"model.glb":primary(r->kind)),"catalogue");
    auto m=manifest(root/dir);
    require(fs::is_regular_file(fs::symlink_status(root/r->relative_source)),"missing primary file");
    require(fingerprint(m)==id&&r->content_hash=="fnv1a64-"+std::to_string(id),"content mismatch");
}
struct Published {Result status;Id id;};
template<class Session,class Writer> Published transaction(Session& session,const fs::path& root,
        sm::EngineId expected,sm::AssetKind kind,const std::string& name,std::stop_token token,
        const char* source,Writer writer){
    active(token);
    require(session.open()&&session.setup().engine==expected&&fs::is_directory(root),"project");
    require(!name.empty()&&name.size()<=128&&std::none_of(name.begin(),name.end(),
            [](unsigned char c){return c<32;}),"name");
    auto& db=session.assets();
    auto temp=root/".mtb-asset-staging";
    require(fs::create_directory(temp),"project publishing busy or incomplete");
    struct Cleanup {
        fs::path path;bool keep=false;
        ~Cleanup(){if(!keep)cleanup_staged(path);}
    } cleanup{temp};
    writer(temp);
    active(token);
    require(fs::is_regular_file(fs::symlink_status(temp/source)),"no primary artifact");
    auto data=manifest(temp);auto id=fingerprint(data);auto dir=directory(id);
    auto relative=dir+"/"+source;
    if(auto r=db.find(id)){
        require(r->logical_name==name&&r->kind==kind&&r->engine==expected,"identity conflict");
        verify_saved(db,root,id);
        require(data==manifest(root/dir),"manifest collision");
        for(auto& entry:fs::directory_iterator(temp))
            verify_file(root/dir/entry.path().filename(),read_piece(entry.path(),64u<<20));
        return {Result::Reused,id};
    }
    for(auto& a:db.records())
        require(path_key(a.relative_source)!=path_key(relative)&&
            (a.engine!=expected||path_key(a.logical_name)!=path_key(name)),"name/path conflict");
    auto dest=root/dir;
    require(fs::symlink_status(dest).type()==fs::file_type::not_found,"existing output");
    active(token);
    fs::rename(temp,dest);cleanup.path.swap(dest);
    active(token);
    require(session.add_asset({id,expected,kind,name,relative,"fnv1a64-"+std::to_string(id),
                              sm::AssetState::Imported}),"catalogue commit");
    cleanup.keep=true;return {Result::Added,id};
}
template<class Session> Published publish(Session& session,const fs::path& root,Output output,
      sm::EngineId expected,sm::AssetKind kind,const std::string& name,std::stop_token token={},
      const std::function<void(const fs::path&)>& extend={},const Bytes* binary=nullptr){
    active(token);
    require(output&&output->result.ok&&output->result.plan.family==family,"no asset");
    require(kind==sm::AssetKind::Building||kind==sm::AssetKind::Background||
            kind==sm::AssetKind::Vehicle||kind==sm::AssetKind::Road||
            (extend&&(kind==sm::AssetKind::Effect||kind==sm::AssetKind::Animation||
                      kind==sm::AssetKind::Image||kind==sm::AssetKind::TileSet||kind==sm::AssetKind::Audio)),"kind");
    auto source=binary?"model.glb":primary(kind);
    return transaction(session,root,expected,kind,name,token,source,[&](const fs::path& temp){
        if(binary){
            require(!extend&&geometry::glb_container_valid(*binary),"model bytes");
            write_new(temp/"model.glb",*binary);
        }else require(c::export_detail::render_prompt(output->result,temp),"export");
        active(token);
        if(extend)extend(temp);
        active(token);
    });
}
} // namespace mtb::asset_core::modes
