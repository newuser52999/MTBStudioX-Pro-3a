#pragma once
// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#include "mode_project.hpp"
#include "../../WindowsNext/Source/Core/floating_origin.hpp"
#include <charconv>
#include <map>
#include <variant>
namespace mtb::asset_core::inputs {
namespace m=modes;
namespace c=m::c;
namespace p=m::prompt;
namespace shape=c::shape_v3;
using UV=std::array<float,2>;
struct Raster {unsigned w=0,h=0,channels=0;Bytes data;};
inline void raster_ok(const Raster& r){
    require(r.w&&r.h&&r.w<=2048&&r.h<=2048&&(r.channels==1||r.channels==3)&&
        r.data.size()==size_t(r.w)*r.h*r.channels,"raster extent");
}
inline bool space(char c){return c==' '||c=='\r'||c=='\n'||c=='\t';}
inline int integer(std::string_view v){
    int i=0;require(!v.empty(),"missing integer");
    auto result=std::from_chars(v.data(),v.data()+v.size(),i);
    require(result.ec==std::errc{}&&result.ptr==v.data()+v.size(),"invalid integer");
    return i;
}
inline Raster netpbm(std::span<const unsigned char> data){
    size_t i=0;
    auto token=[&](){
        while(i<data.size()){
            if(space(char(data[i])))++i;
            else if(data[i]=='#'){while(i<data.size()&&data[i]!='\n')++i;}
            else break;
        }
        auto b=i;
        while(i<data.size()&&!space(char(data[i])))++i;
        require(i>b&&i-b<=16&&i<data.size()&&i<=4096,"netpbm header");
        return std::string_view(reinterpret_cast<const char*>(data.data()+b),i-b);
    };
    auto magic=token();require(magic=="P5"||magic=="P6","use P5 or P6");
    int w=integer(token()),h=integer(token());
    require(w>0&&h>0&&w<=2048&&h<=2048&&integer(token())==255,"image dimensions or depth");
    const unsigned channels=magic=="P6"?3:1;
    size_t count=size_t(w)*h*channels;
    auto sep=data[i++];
    if(sep=='\r'&&data.size()-i==count+1&&data[i]=='\n')++i;
    require(data.size()-i==count,"image length");
    return {unsigned(w),unsigned(h),channels,Bytes(data.begin()+i,data.end())};
}
inline Triple normalise(const c::V3& a){
    double length=std::hypot(a[0],a[1],a[2]);
    require(std::isfinite(length)&&length>1.e-14,"degenerate vector");
    return {float(a[0]/length),float(a[1]/length),float(a[2]/length)};
}
inline c::V3 wide(const Triple& v){return {v[0],v[1],v[2]};}
inline void triangle(const c::MeshLod& mesh,size_t i){
    auto at=[&](size_t j){
        auto index=mesh.indices[i+j];require(index<mesh.vertices.size(),"index");return wide(mesh.vertices[index]);
    };
    auto a=at(0);normalise(c::cross(c::sub(at(1),a),c::sub(at(2),a)));
}
// Only local vertex data is read. Material/library references are never opened.
inline c::Mesh obj(std::string_view text,std::stop_token stop={},world::Point origin={}){
    require(!text.empty()&&text.size()<=(8u<<20)&&text.find('\0')==text.npos,"OBJ text");
    std::vector<Triple> positions,normals;
    std::vector<UV> uvs;
    c::Mesh result;auto& mesh=result.lod[0];
    std::map<std::pair<int,int>,unsigned> refs;
    std::vector<c::V3> sums;
    std::set<std::array<int,3>> faces;
    struct Corner{int v,t,n;};
    auto resolve=[](std::string_view s,size_t size){
        int k=integer(s);require(k&&k>=-int(size)&&k<=int(size),"OBJ reference");
        return k>0?k-1:int(size)+k;
    };
    auto corner=[&](std::string_view s){
        auto first=s.find('/');Corner a{resolve(s.substr(0,first),positions.size()),-1,-1};
        if(first==s.npos)return a;
        s.remove_prefix(first+1);auto cut=s.find('/');
        if(cut!=0)a.t=resolve(s.substr(0,cut),uvs.size());
        if(cut!=s.npos)a.n=resolve(s.substr(cut+1),normals.size());
        return a;
    };
    auto face=[&](std::array<Corner,3> f){
        require(faces.size()<40000,"OBJ triangle cap");
        auto a=wide(positions[f[0].v]),b=wide(positions[f[1].v]),d=wide(positions[f[2].v]);
        auto fn=c::cross(c::sub(b,a),c::sub(d,a));normalise(fn);
        std::array<int,3> key{f[0].v,f[1].v,f[2].v};std::sort(key.begin(),key.end());
        require(faces.insert(key).second,"duplicate face");
        unsigned drop=0;
        for(unsigned k=1;k<3;k++)if(std::abs(fn[k])>std::abs(fn[drop]))drop=k;
        for(auto u:f){
            auto [it,added]=refs.try_emplace({u.v,u.n},unsigned(mesh.vertices.size()));
            auto ix=it->second;auto v=positions[u.v];
            if(added){
                require(ix<50000,"OBJ vertex cap");
                mesh.vertices.push_back(v);mesh.normals.push_back(u.n<0?Triple{}:normals[u.n]);
                sums.push_back({});
            }
            if(u.n<0)sums[ix]=c::add(sums[ix],fn);
            mesh.indices.push_back(ix);
            mesh.corner_uv.push_back(u.t<0?UV{v[(drop+1)%3],v[(drop+2)%3]}:uvs[u.t]);
        }
    };
    size_t lines=0;
    while(!text.empty()){
        if(!(lines++%128))active(stop);
        auto end=text.find('\n');auto line=text.substr(0,end);
        text.remove_prefix(end==text.npos?text.size():end+1);
        require(line.size()<=4096&&lines<=300000,"OBJ line limit");
        std::istringstream in{std::string(line.substr(0,line.find('#')))};in.imbue(std::locale::classic());
        std::string tag,extra;if(!(in>>tag))continue;
        if(tag=="v"||tag=="vn"||tag=="vt"){
            Triple v{};int size=tag=="vt"?2:3;
            if(tag=="v"){
                world::Point point;
                require(bool(in>>point.x>>point.y>>point.z),"vertex");
                const auto local=world::offset(point,origin);
                require(world::finite(local)&&std::max({std::abs(local.x),std::abs(local.y),std::abs(local.z)})<=1e6,"coordinate");
                v={float(local.x),float(local.y),float(local.z)};
            } else {
                for(int j=0;j<size;j++)require(bool(in>>v[j])&&std::isfinite(v[j])&&std::abs(v[j])<=1e6,"coordinate");
            }
            require(!(in>>extra),"unsupported vector");
            if(tag=="v")positions.push_back(v);
            else if(tag=="vn")normals.push_back(normalise(wide(v)));
            else uvs.push_back({v[0],v[1]});
            require(positions.size()<=50000&&normals.size()<=50000&&uvs.size()<=120000,"OBJ table cap");
        }else if(tag=="f"){
            std::array<Corner,4> corners{};unsigned n=0;
            while(in>>extra){require(n<4,"triangulate polygons first");corners[n++]=corner(extra);}
            require(n>=3,"incomplete face");
            if(n==4){
                auto at=[&](int i){return wide(positions[corners[i%4].v]);};
                c::V3 prev{};
                for(int j=0;j<4;j++){
                    auto dir=c::cross(c::sub(at(j+1),at(j)),c::sub(at(j+2),at(j+1)));
                    auto unit=wide(normalise(dir));if(j)require(c::dot(prev,unit)>.9999,"nonplanar or concave quad");
                    prev=unit;
                }
            }
            face({corners[0],corners[1],corners[2]});
            if(n==4)face({corners[0],corners[2],corners[3]});
        }else require(tag=="o"||tag=="g"||tag=="s"||tag=="mtllib"||tag=="usemtl","unsupported OBJ directive");
    }
    require(!mesh.indices.empty(),"no triangles");
    for(auto [pair,index]:refs)if(pair.second<0)mesh.normals[index]=normalise(sums[index]);
    result.ok=true;return result;
}
inline c::Mesh profile(const Recipe& recipe,std::stop_token stop={}){
    validate(recipe);require((recipe.sides+1)*(recipe.rings.size()+2)<=50000&&
        size_t(recipe.sides)*recipe.rings.size()<=20000,"profile export cap");
    c::Mesh model;
    for(int i=0;i<3;i++){
        auto source=revolve(recipe,i,stop);inspect(source,recipe,i);
        auto& dest=model.lod[i];
        for(auto& v:source.vertices){dest.vertices.push_back(v.p);dest.normals.push_back(v.n);}
        for(auto ix:source.indices){
            auto& v=source.vertices[ix];dest.indices.push_back(ix);dest.corner_uv.push_back({v.u,v.v});
        }
    }
    model.ok=true;return model;
}
} // namespace mtb::asset_core::inputs
