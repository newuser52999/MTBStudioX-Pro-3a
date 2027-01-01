#pragma once
// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#include "model_surfaces.hpp"
namespace mtb::asset_core::models::uv {
struct Options {
    bool secondary=true, respect_seams=false;
    unsigned size=2048, padding=3;
    double angle=0; // zero selects the generation plan's detail control
};
struct Rect { unsigned x=0,y=0,w=0,h=0; };
struct Layout {
    std::vector<UV> corners; // glTF coordinates, in original triangle order
    std::vector<unsigned> island;
    std::vector<Rect> tiles;
    unsigned boundary=0,nonmanifold=0,cuts=0,splits=0;
    double angle=0,density=0,coverage=0,stretch=1;
};
using Levels=std::array<Layout,3>;
using XY=std::array<double,2>;
inline double turn(XY a,XY b,XY p){
    return (b[0]-a[0])*(p[1]-a[1])-(b[1]-a[1])*(p[0]-a[0]);
}
// Strict triangle intersection. Shared endpoints and edges have zero area.
using Tri=std::array<XY,3>;
inline bool separated(const Tri& a,const Tri& b){
    for(unsigned j=0;j<3;j++){
        auto p=a[j],q=a[(j+1)%3];
        if(turn(p,q,b[0])<=0&&turn(p,q,b[1])<=0&&turn(p,q,b[2])<=0)return true;
    }
    return false;
}
struct Chart {
    std::vector<unsigned> faces;
    double width=0,height=0;
    Rect tile;
    V normal{};
};
inline bool clear(const Chart& chart,const std::vector<Tri>& coords,std::stop_token stop){
    struct Box { double left,right,bottom,top; unsigned f; };
    std::vector<Box> boxes;
    for(auto f:chart.faces){
        auto& t=coords[f];
        if(turn(t[0],t[1],t[2])<=0)return false;
        Box r{t[0][0],t[0][0],t[0][1],t[0][1],f};
        for(auto p:t){
            r.left=std::min(r.left,p[0]);r.right=std::max(r.right,p[0]);
            r.bottom=std::min(r.bottom,p[1]);r.top=std::max(r.top,p[1]);
        }
        boxes.push_back(r);
    }
    std::sort(boxes.begin(),boxes.end(),[](auto a,auto b){return a.left<b.left;});
    size_t work=0;
    for(size_t i=0;i<boxes.size();i++){
        auto a=boxes[i];if(!(i%256))active(stop);
        for(size_t j=i+1;j<boxes.size()&&boxes[j].left<a.right;j++){
            if(++work>4000000)return false;
            auto b=boxes[j];if(b.top<=a.bottom||a.top<=b.bottom)continue;
            if(!separated(coords[a.f],coords[b.f])&&!separated(coords[b.f],coords[a.f]))return false;
        }
    }
    return true;
}
inline void validate(const Options& opt){
    require(opt.size>=64&&opt.size<=8192&&!(opt.size&(opt.size-1)),"UV atlas power of two 64..8192");
    require(opt.padding>0&&opt.padding<=opt.size/8,"UV gutter");
    require(opt.angle==0||(opt.angle>=5&&opt.angle<=75),"UV angle 5..75");
}
inline Layout unwrap(const c::MeshLod& mesh,const Options& opt,double detail,std::stop_token stop={}){
    active(stop);validate(opt);
    require(detail>=0&&detail<=1,"UV detail");
    require(!mesh.indices.empty()&&mesh.indices.size()%3==0&&mesh.indices.size()<=120000&&
            mesh.vertices.size()<=50000&&(!opt.respect_seams||mesh.corner_uv.size()==mesh.indices.size()),"UV mesh limits");
    Layout out;out.angle=opt.angle?opt.angle:54-20*detail;
    const double limit=std::cos(out.angle*c::pi/180);
    const unsigned count=unsigned(mesh.indices.size()/3);
    auto point=[&](unsigned i){return mesh.vertices[mesh.indices[i]];};
    auto pos=[&](unsigned f,unsigned k){return in::wide(point(3*f+k));};
    auto next=[](unsigned i){return i-i%3+(i+1)%3;};
    struct Face {
        V normal;double area;
        std::vector<unsigned> join,barrier;
    };
    std::vector<Face> face(count);
    std::map<std::pair<Triple,Triple>,std::vector<unsigned>> edges;
    for(unsigned f=0;f<count;f++){
        if(!(f%256))active(stop);
        in::triangle(mesh,3*f);
        auto n=c::cross(c::sub(pos(f,1),pos(f,0)),c::sub(pos(f,2),pos(f,0)));
        face[f].area=length(n)*.5;face[f].normal=c::mul(n,.5/face[f].area);
        for(unsigned i=3*f;i<3*f+3;i++){
            auto a=point(i),b=point(next(i));
            for(auto v:a)require(std::abs(v)<=1.e6,"UV position");
            if(opt.respect_seams)for(auto v:mesh.corner_uv[i])require(std::isfinite(v),"UV seam data");
            if(b<a)std::swap(a,b);
            edges[{a,b}].push_back(i);
        }
    }
    for(auto& [edge,sides]:edges){
        if(sides.size()==1){out.boundary++;continue;}
        if(sides.size()!=2){
            out.nonmanifold++;
            for(auto i:sides)face[i/3].barrier.push_back(i/3);
            continue;
        }
        unsigned a=sides[0],b=sides[1],i=a/3,j=b/3;
        bool cut=point(a)!=point(next(b))||c::dot(face[i].normal,face[j].normal)<limit||
            (opt.respect_seams&&(mesh.corner_uv[a]!=mesh.corner_uv[next(b)]||mesh.corner_uv[next(a)]!=mesh.corner_uv[b]));
        if(cut){face[i].barrier.push_back(j);face[j].barrier.push_back(i);}
        else{face[i].join.push_back(j);face[j].join.push_back(i);}
    }
    // Bound the normal cone as well as the dihedral angle to prevent long curved strips folding over.
    out.island.resize(count,count);
    std::vector<Chart> charts;
    std::vector<Tri> coords(count);
    for(unsigned seed=0;seed<count;seed++){
        if(out.island[seed]!=count)continue;
        active(stop);
        unsigned label=unsigned(charts.size());
        auto& ch=charts.emplace_back();ch.normal=face[seed].normal;ch.faces.push_back(seed);out.island[seed]=label;
        for(size_t j=0;j<ch.faces.size();j++){
            auto f=ch.faces[j];
            if(std::find(face[f].barrier.begin(),face[f].barrier.end(),f)!=face[f].barrier.end())continue;
            for(auto g:face[f].join){
                if(out.island[g]!=count||c::dot(face[seed].normal,face[g].normal)<limit)continue;
                bool forbidden=false;
                for(auto k:face[g].barrier)if(k==g||out.island[k]==label)forbidden=true;
                if(!forbidden){out.island[g]=label;ch.faces.push_back(g);}
            }
        }
    }
    std::vector<unsigned> region(count);
    for(size_t index=0;index<charts.size();){
        active(stop);
        auto& ch=charts[index];auto seed=ch.faces.front();auto origin=pos(seed,0);
        V n=ch.normal;
        V axis=c::cross(n,std::abs(n[0])<.8?V{1,0,0}:V{0,1,0});
        axis=c::mul(axis,1/length(axis));auto up=c::cross(n,axis);
        double surface=0,area=0,stretch=1;
        for(auto f:ch.faces){
            out.island[f]=unsigned(index);
            for(unsigned k=0;k<3;k++){
                auto p=c::sub(pos(f,k),origin);
                coords[f][k]={c::dot(axis,p),c::dot(up,p)};
            }
            auto cosine=c::dot(n,face[f].normal);
            stretch=std::max(stretch,1/cosine);
            surface+=face[f].area;area+=face[f].area*cosine;
        }
        if(!clear(ch,coords,stop)){
            require(ch.faces.size()>1,"UV projection collapse");
            // Subdivide the breadth-first traversal, keeping every resulting component connected.
            auto ids=std::move(ch.faces);
            for(size_t i=0;i<ids.size();i++)region[ids[i]]=i<ids.size()/2?1:2;
            bool first=true;
            for(auto start:ids)if(region[start]){
                unsigned side=region[start];region[start]=0;
                Chart part;part.normal=n;part.faces.push_back(start);
                for(size_t j=0;j<part.faces.size();j++)for(auto g:face[part.faces[j]].join)
                    if(region[g]==side){region[g]=0;part.faces.push_back(g);}
                if(first)charts[index]=std::move(part);else charts.push_back(std::move(part));
                first=false;
            }
            ++out.splits;continue;
        }
        out.stretch=std::max(out.stretch,stretch);
        // Find a compact oriented box then equalise mean texel density across islands.
        double best=std::numeric_limits<double>::infinity(),cs=1,sn=0,x0=0,y0=0;
        double scale=std::sqrt(surface/area);
        for(unsigned r=0;r<24;r++){
            double a=r*c::pi/48,u=std::cos(a),v=std::sin(a);
            double l=1e30,b=1e30,h=-l,t=-b;
            for(auto f:ch.faces)for(auto p:coords[f]){
                double x=u*p[0]-v*p[1],y=v*p[0]+u*p[1];
                l=std::min(l,x);h=std::max(h,x);b=std::min(b,y);t=std::max(t,y);
            }
            if((h-l)*(t-b)<best){
                best=(h-l)*(t-b);cs=u;sn=v;x0=l;y0=b;ch.width=h-l;ch.height=t-b;
            }
        }
        bool rotate=ch.height>ch.width;
        for(auto f:ch.faces)for(auto& p:coords[f]){
            double x=cs*p[0]-sn*p[1]-x0,y=sn*p[0]+cs*p[1]-y0;
            p=rotate?XY{(ch.height-y)*scale,x*scale}:XY{x*scale,y*scale};
        }
        if(rotate)std::swap(ch.width,ch.height);
        ch.width*=scale;ch.height*=scale;++index;
    }
    for(auto& [edge,sides]:edges)if(sides.size()==2&&out.island[sides[0]/3]!=out.island[sides[1]/3])out.cuts++;
    std::vector<unsigned> order;
    double longest=0;
    for(unsigned i=0;i<charts.size();i++){order.push_back(i);longest=std::max(longest,charts[i].width);}
    std::stable_sort(order.begin(),order.end(),[&](auto a,auto b){return charts[a].height>charts[b].height;});
    // Best-fit decreasing shelves, integer pixel gutters on both sides.
    auto pack=[&](double density){
        active(stop);
        std::multimap<unsigned,unsigned> shelves;
        unsigned bottom=0;
        for(auto i:order){
            auto& ch=charts[i];
            auto extent=[&](double d){return std::max(1u,unsigned(std::ceil(d*density)))+2*opt.padding;};
            auto w=extent(ch.width),h=extent(ch.height);
            if(w>opt.size)return false;
            auto it=shelves.lower_bound(w);
            unsigned x=0,y=bottom;
            if(it==shelves.end()){
                bottom+=h;if(bottom>opt.size)return false;
            }else{x=opt.size-it->first;y=it->second;shelves.erase(it);}
            ch.tile={x,y,w,h};shelves.emplace(opt.size-x-w,y);
        }
        return true;
    };
    require(longest>0&&pack(0),"UV atlas too small for padding");
    double lo=0,hi=opt.size/longest;
    for(unsigned pass=0;pass<28;pass++){
        auto mid=(lo+hi)*.5;if(pack(mid))lo=mid;else hi=mid;
    }
    require(lo>0&&pack(lo),"UV packing failure");
    out.density=lo;out.corners.resize(count*3);
    for(auto& ch:charts){
        auto r=ch.tile;out.tiles.push_back(r);
        for(auto f:ch.faces){
            for(unsigned k=0;k<3;k++){
                auto& p=coords[f][k];
                UV q{float((r.x+opt.padding+p[0]*lo)/opt.size),float((r.y+opt.padding+p[1]*lo)/opt.size)};
                out.corners[3*f+k]=q;p={q[0],q[1]};
                require(p[0]*opt.size>=r.x+opt.padding&&p[0]*opt.size<=r.x+r.w-opt.padding&&
                        p[1]*opt.size>=r.y+opt.padding&&p[1]*opt.size<=r.y+r.h-opt.padding,"UV gutter loss");
            }
            auto& t=coords[f];out.coverage+=.5*turn(t[0],t[1],t[2]);
        }
        require(clear(ch,coords,stop),"UV overlap or collapse at float precision");
    }
    require(out.coverage>0&&out.coverage<=1,"UV coverage");active(stop);return out;
}
} // namespace mtb::asset_core::models::uv
