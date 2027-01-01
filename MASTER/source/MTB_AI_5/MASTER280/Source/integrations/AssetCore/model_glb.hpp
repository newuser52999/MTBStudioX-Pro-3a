#pragma once
#include "uv.hpp"

namespace mtb::asset_core::models {
// Embedded RGB8 PNG with stored DEFLATE blocks keeps the offline C++ build portable.
inline Bytes png_frame(unsigned width,unsigned height,bool gray16,const Bytes& raw){
    require(width&&height&&width<=4096&&height<=4096&&raw.size()==height*(1+width*(gray16?2:3)),"PNG dimensions");
    Bytes data{137,80,78,71,13,10,26,10};
    auto big=[](Bytes& b,std::uint32_t x){for(int i=24;i>=0;i-=8)b.push_back((x>>i)&255);};
    auto chunk=[&](std::string_view tag,const Bytes& body){
        big(data,unsigned(body.size()));auto start=data.size();
        data.insert(data.end(),tag.begin(),tag.end());data.insert(data.end(),body.begin(),body.end());
        static constexpr auto table=[]{
            std::array<std::uint32_t,256> lut{};
            for(unsigned i=0;i<256;i++){
                unsigned v=i;
                for(int j=0;j<8;j++)v=(v>>1)^((v&1)?0xedb88320u:0u);
                lut[i]=v;
            }
            return lut;
        }();
        std::uint32_t crc=~0u;
        for(size_t i=start;i<data.size();i++){
            crc=table[(crc^data[i])&255]^(crc>>8);
        }
        big(data,~crc);
    };
    Bytes header;big(header,unsigned(width));big(header,unsigned(height));
    header.insert(header.end(),{static_cast<unsigned char>(gray16?16:8),static_cast<unsigned char>(gray16?0:2),0,0,0});chunk("IHDR",header);
    Bytes z{0x78,1};z.reserve(raw.size()+raw.size()/1000+64);data.reserve(z.capacity()+80);
    for(size_t i=0;i<raw.size();){
        unsigned n=unsigned(std::min<size_t>(65535,raw.size()-i));
        z.push_back(i+n==raw.size());word(z,n|((~n&65535u)<<16));
        z.insert(z.end(),raw.begin()+i,raw.begin()+i+n);i+=n;
    }
    unsigned a=1,b=0;for(auto x:raw){a=(a+x)%65521;b=(a+b)%65521;}
    big(z,a|(b<<16));chunk("IDAT",z);chunk("IEND",{});return data;
}
inline Bytes png(const c::Material& mat,unsigned channel){
    require(channel<3&&mat.width>=1&&mat.width<=512&&mat.height>=1&&mat.height<=512,"texture extent");
    const auto count=mat.width*mat.height;
    require(mat.base_color.size()==3*count&&mat.normal.size()==3*count&&mat.occlusion.size()==count&&
            mat.roughness.size()==count&&mat.metallic.size()==count,"texture layout");
    Bytes raw;
    auto byte=[&](double v){require(std::isfinite(v),"texture data");raw.push_back(std::lround(255*std::clamp(v,0.,1.)));};
    for(size_t i=0;i<count;i++){
        if(i%mat.width==0)raw.push_back(0);
        if(!channel)for(unsigned j=0;j<3;j++)raw.push_back(mtb::ai::generators::formats::display_byte(
            mat.base_color[i*3+j],mtb::ai::generators::formats::InputColor::Linear));
        else if(channel==1)for(unsigned j=0;j<3;j++)byte(.5+.5*mat.normal[3*i+j]);
        else{byte(mat.occlusion[i]);byte(mat.roughness[i]);byte(mat.metallic[i]);}
    }
    return png_frame(unsigned(mat.width),unsigned(mat.height),false,raw);
}
struct Point {
    Triple p,n;
    UV uv;
    V tangent{};
    int sign=1;
    UV second{};
};
struct Indexed {
    std::vector<Point> points;
    std::vector<unsigned> indices;
    Bounds box;
    unsigned fallback_uv=0;
};
// Split UV seams, hard edges and mirrored charts. Reuse identical corners.
inline Indexed index_mesh(const c::MeshLod& src,std::stop_token token={},const uv::Layout* layout=nullptr,bool secondary=true){
    active(token);
    require(!src.indices.empty()&&src.indices.size()<=120000&&src.indices.size()%3==0&&
            src.vertices.size()<=50000&&src.vertices.size()==src.normals.size()&&
            src.corner_uv.size()==src.indices.size(),"invalid mesh layout");
    if(layout)require(layout->corners.size()==src.indices.size(),"atlas cardinality");
    std::map<std::tuple<Triple,Triple,UV,int>,unsigned> lookup;
    Indexed dst{};
    for(size_t i=0;i<src.indices.size();i+=3){
        if(!(i%1023))active(token);
        in::triangle(src,i);
        std::array<Point,3> face{};
        for(unsigned j=0;j<3;j++){
            auto k=src.indices[i+j];auto& v=face[j];
            v.p=src.vertices[k];v.n=src.normals[k];v.uv=src.corner_uv[i+j];v.uv[1]=1-v.uv[1];
            if(layout&&!secondary)v.uv=layout->corners[i+j];
            for(float x:v.p)require(std::abs(x)<=1.e6,"position range");
            require(std::abs(length(in::wide(v.n))-1)<.001,"unit normal");
            for(float x:v.uv)require(std::abs(x)<=1.e6,"texture coordinates");
        }
        auto diff=[&](unsigned j){return c::sub(in::wide(face[j].p),in::wide(face[0].p));};
        auto u=diff(1),v=diff(2);
        double s=face[1].uv[0]-face[0].uv[0],t=face[1].uv[1]-face[0].uv[1];
        double r=face[2].uv[0]-face[0].uv[0],q=face[2].uv[1]-face[0].uv[1];
        double det=s*q-r*t;
        V tangent=u,bitangent=v;
        if(std::abs(det)>1e-12){
            tangent=c::mul(c::sub(c::mul(u,q),c::mul(v,t)),1/det);
            bitangent=c::mul(c::sub(c::mul(v,s),c::mul(u,r)),1/det);
        }else ++dst.fallback_uv;
        for(auto& vert:face){
            auto n=in::wide(vert.n);
            vert.sign=c::dot(c::cross(n,tangent),bitangent)<0?-1:1;
            auto [it,inserted]=lookup.try_emplace({vert.p,vert.n,vert.uv,vert.sign},unsigned(dst.points.size()));
            if(inserted){
                if(dst.points.empty())dst.box.low=dst.box.high=vert.p;
                for(unsigned k=0;k<3;k++){
                    dst.box.low[k]=std::min(dst.box.low[k],vert.p[k]);
                    dst.box.high[k]=std::max(dst.box.high[k],vert.p[k]);
                }
                dst.points.push_back(vert);
            }
            dst.indices.push_back(it->second);
            auto& acc=dst.points[it->second].tangent;
            acc=c::add(acc,c::mul(tangent,1/std::max(1e-14,length(tangent))));
        }
    }
    for(auto& point:dst.points){
        auto n=unit(in::wide(point.n)),t=point.tangent;
        t=c::sub(t,c::mul(n,c::dot(n,t)/c::dot(n,n)));
        if(length(t)<1e-8)t=c::cross(n,std::abs(n[0])<.85?V{1,0,0}:V{0,1,0});
        point.tangent=unit(t);
    }
    if(layout&&secondary){
        // Split after accumulating tangents so adding a lightmap cannot alter normal mapping.
        auto base=std::move(dst.points);dst.points.clear();
        std::map<std::pair<unsigned,UV>,unsigned> splits;
        for(unsigned i=0;i<dst.indices.size();i++){
            auto idx=dst.indices[i];auto q=layout->corners[i];
            auto [it,added]=splits.try_emplace({idx,q},unsigned(dst.points.size()));
            if(added){auto copy=base[idx];copy.second=q;dst.points.push_back(copy);}
            dst.indices[i]=it->second;
        }
    }
    return dst;
}
struct ExportInfo {
    unsigned levels=0;
    std::array<unsigned,3> points{},triangles{},fallback_uv{};
    Bounds box{};
};
using MapSource=std::function<Bytes(unsigned)>;
inline Bytes encode_model(const m::prompt::AssetPreview& asset,ExportInfo& info,std::stop_token token={},const MapSource& replacement={},
        const uv::Levels* layouts=nullptr,bool secondary=true){
    active(token);auto& mesh=asset.geometry;
    bool single=mesh.lod[1].indices.empty();m::inspect_product(asset,single);
    info={};info.levels=single?1u:3u;
    Bytes bin;
    std::ostringstream j,access,views;
    for(auto p:{&j,&access,&views}){p->imbue(std::locale::classic());*p<<std::setprecision(9);}
    auto triple=[&](std::ostream& s,Triple x){s<<"["<<x[0]<<","<<x[1]<<","<<x[2]<<"]";};
    auto number=[&](float v){word(bin,std::bit_cast<std::uint32_t>(v));};
    j<<R"({"asset":{"version":"2.0","generator":"MTBStudioX Asset Generator V)"<<(layouts?90:70)<<R"("},"scene":0,"scenes":[)";
    for(unsigned i=0;i<info.levels;i++)j<<(i?",":"")<<R"({"name":"LOD)"<<i<<R"(","nodes":[)"<<i<<"]}";
    j<<R"(],"nodes":[)";
    for(unsigned i=0;i<info.levels;i++)j<<(i?",":"")<<R"({"name":"LOD)"<<i<<R"(","mesh":)"<<i<<"}";
    j<<R"(],"meshes":[)";
    for(unsigned i=0;i<info.levels;i++){
        bool extra=layouts&&secondary;
        unsigned stride=extra?56:48,base=(extra?6:5)*i;
        auto lod=index_mesh(mesh.lod[i],token,layouts?&(*layouts)[i]:nullptr,secondary);
        auto n=info.points[i]=unsigned(lod.points.size());
        auto size=unsigned(lod.indices.size());info.triangles[i]=size/3;info.fallback_uv[i]=lod.fallback_uv;
        if(!i)info.box=lod.box;
        for(unsigned k=0;k<3;k++){
            info.box.low[k]=std::min(info.box.low[k],lod.box.low[k]);info.box.high[k]=std::max(info.box.high[k],lod.box.high[k]);
        }
        j<<(i?",":"")<<R"({"name":"LOD)"<<i<<R"(","primitives":[{"attributes":{"POSITION":)"<<base
          <<R"(,"NORMAL":)"<<base+1<<R"(,"TEXCOORD_0":)"<<base+2<<R"(,"TANGENT":)"<<base+3;
        if(extra)j<<R"(,"TEXCOORD_1":)"<<base+4;
        j<<R"(},"indices":)"<<base+(extra?5:4)<<R"(,"material":0}]})";
        views<<(i?",":"")<<R"({"buffer":0,"target":34962,"byteStride":)"<<stride<<R"(,"byteOffset":)"<<bin.size()
             <<R"(,"byteLength":)"<<stride*n<<"},";
        for(auto& p:lod.points){
            for(auto x:p.p)number(x);
            for(auto x:p.n)number(x);
            for(auto x:p.uv)number(x);
            for(auto x:p.tangent)number(float(x));
            number(float(p.sign));
            if(extra)for(float x:p.second)number(x);
        }
        bool useShortIndices=n<=65535;
        views<<R"({"buffer":0,"target":34963,"byteOffset":)"<<bin.size()<<R"(,"byteLength":)"<<(useShortIndices?2:4)*size<<"}";
        for(auto ix:lod.indices){
            if(useShortIndices){bin.push_back(ix&255);bin.push_back(ix>>8);}else word(bin,ix);
        }
        while(bin.size()%4)bin.push_back(0);
        constexpr unsigned offset[]{0,12,24,32,48},components[]{3,3,2,4,2};
        for(unsigned k=0;k<(extra?5u:4u);k++){
            access<<((i||k)?",":"")<<R"({"componentType":5126,"bufferView":)"<<i*2<<R"(,"count":)"<<n
                <<R"(,"byteOffset":)"<<offset[k]<<R"(,"type":"VEC)"<<components[k]<<'"';
            if(!k){access<<R"(,"min":)";triple(access,lod.box.low);access<<R"(,"max":)";triple(access,lod.box.high);}
            access<<"}";
        }
        access<<R"(,{"componentType":)"<<(useShortIndices?5123:5125)<<R"(,"type":"SCALAR","bufferView":)"<<2*i+1<<R"(,"count":)"<<size<<"}";
        require(bin.size()<(16u<<20),"model byte limit");
    }
    j<<R"(],"materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0},"metallicRoughnessTexture":{"index":2}},"normalTexture":{"index":1},"occlusionTexture":{"index":2}}],"textures":[{"source":0},{"source":1},{"source":2}],"images":[)";
    for(unsigned k=0;k<3;k++){
        active(token);auto texture=replacement?replacement(k):png(asset.material,k);
        views<<R"(,{"buffer":0,"byteOffset":)"<<bin.size()<<R"(,"byteLength":)"<<texture.size()<<"}";
        j<<(k?",":"")<<R"({"mimeType":"image/png","bufferView":)"<<info.levels*2+k<<"}";
        bin.insert(bin.end(),texture.begin(),texture.end());while(bin.size()%4)bin.push_back(0);
    }
    j<<R"(],"extras":{"collisionMin":)";triple(j,info.box.low);j<<R"(,"collisionMax":)";triple(j,info.box.high);
    j<<R"(},"buffers":[{"byteLength":)"<<bin.size()<<R"(}],"bufferViews":[)"<<views.str()<<R"(],"accessors":[)"<<access.str()<<"]}";
    active(token);auto glb=finish_glb(j.str(),bin);require(glb.size()<=(16u<<20),"model byte limit");return glb;
}
} // namespace mtb::asset_core::models
