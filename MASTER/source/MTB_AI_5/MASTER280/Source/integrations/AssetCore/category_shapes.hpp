#pragma once
// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#include "inputs.hpp"
#include "../../WindowsNext/Source/Core/sprite_atlas.hpp"
namespace mtb::asset_core::categories {
namespace c=modes::c;
namespace in=inputs;
using V=c::V3;
using K=sm::AssetKind;
using O=stage::ObjectKind;
enum class Group {Nature,Construction,Gameplay,Production};
enum class Type {
    Oak,Pine,Grass,Fern,Boulder,Crystal,Mushroom,Log,
    Cabin,Tower,Bridge,Column,Road,Ramp,Sign,Checkpoint,Fence,Bench,
    Rover,Crate,Toolbox,Collectible,Door,Barrier,Platform,Hazard,
    Lamp,Sprite,Sheet,Material,Texture,Particles,Animation,Camera,Simulation,Sound,Count
};
struct Spec {
    Type type;Group group;const char* name;const char* surface;K kind;
    O interaction=O::Static;bool solid=true;
};
inline constexpr Group N=Group::Nature,B=Group::Construction,G=Group::Gameplay,P=Group::Production;
inline constexpr std::array<Spec,unsigned(Type::Count)> catalog{{
    {Type::Oak,N,"oak","wood",K::Background},
    {Type::Pine,N,"pine","wood",K::Background},
    {Type::Grass,N,"grass","fabric",K::Background,O::Static,false},
    {Type::Fern,N,"fern","fabric",K::Background,O::Static,false},
    {Type::Boulder,N,"boulder","stone",K::Background},
    {Type::Crystal,N,"crystal","stone",K::Background},
    {Type::Mushroom,N,"mushroom","wood",K::Background,O::Static,false},
    {Type::Log,N,"log","wood",K::Background},
    {Type::Cabin,B,"cabin","wood",K::Building},
    {Type::Tower,B,"tower","stone",K::Building},
    {Type::Bridge,B,"bridge","wood",K::Road},
    {Type::Column,B,"column","stone",K::Building},
    {Type::Road,B,"road","stone",K::Road},
    {Type::Ramp,B,"ramp","metal",K::Road},
    {Type::Sign,B,"sign","metal",K::Road,O::Static,false},
    {Type::Checkpoint,B,"checkpoint","metal",K::Road,O::Static,false},
    {Type::Fence,B,"fence","wood",K::Building},
    {Type::Bench,B,"bench","wood",K::Building},
    {Type::Rover,G,"rover","metal",K::Vehicle},
    {Type::Crate,G,"crate","wood",K::Building,O::Destructible},
    {Type::Toolbox,G,"toolbox","metal",K::Background,O::Pickup,false},
    {Type::Collectible,G,"collectible","metal",K::Background,O::Pickup,false},
    {Type::Door,G,"door","wood",K::Building,O::Door},
    {Type::Barrier,G,"barrier","stone",K::Road,O::Destructible},
    {Type::Platform,G,"platform","metal",K::Building,O::Platform},
    {Type::Hazard,G,"hazard","metal",K::Building,O::Hazard,false},
    {Type::Lamp,P,"lamp","metal",K::Effect,O::Static,false},
    {Type::Sprite,P,"sprite","fabric",K::Image,O::Static,false},
    {Type::Sheet,P,"sheet","metal",K::TileSet,O::Static,false},
    {Type::Material,P,"material","stone",K::Background,O::Static,false},
    {Type::Texture,P,"texture","wood",K::Image,O::Static,false},
    {Type::Particles,P,"particles","metal",K::Effect,O::Static,false},
    {Type::Animation,P,"animation","metal",K::Animation,O::Static,false},
    {Type::Camera,P,"camera","metal",K::Animation,O::Static,false},
    {Type::Simulation,P,"simulation","wood",K::Animation,O::Static,false},
    {Type::Sound,P,"sound","metal",K::Audio,O::Static,false}
}};
inline const Spec& describe(Type t){
    require(unsigned(t)<catalog.size()&&catalog[unsigned(t)].type==t,"unknown category");
    return catalog[unsigned(t)];
}
inline Type parse(std::string_view key){
    for(auto& d:catalog)if(key==d.name)return d.type;
    throw Error("unknown category, see --list");
}
enum Paint {Bark,Leaf,Lime,Rock,Steel,Dark,Gold,Cream,Red,Blue,Glass,Light,Clay,Tyre,Aqua,White};
inline constexpr unsigned colors[]={0x884d2d,0x32714a,0x84b849,0x938f87,0x8095a0,0x2a3540,0xf6ab27,0xe2cb99,
    0xc54836,0x3279ac,0x64baca,0xffe195,0xb46c4e,0x20222a,0x32b7a4,0xf3f2df};
struct Assembly {
    c::MeshLod& dst;
    unsigned lod;
    Id seed;
    double style;
    double random(unsigned i)const{Id state=seed+0x9e3779b97f4a7c15ULL*(i+1);return c::random01(state);}
    // Individual hard-edge faces share four vertices. Texture regions are padded
    // to avoid pulling a neighbour's palette into a face at native resolution.
    void face(V a,V b,V d,V e,unsigned paint,bool tri=false){
        auto normal=in::normalise(c::cross(c::sub(b,a),c::sub(d,a)));
        auto start=unsigned(dst.vertices.size());
        auto uv=[&](float u,float v){return in::UV{((paint%4)+.13f+.74f*u)*.25f,((paint/4)+.13f+.74f*v)*.25f};};
        for(auto v:{a,b,d,e}){
            dst.vertices.push_back({float(v[0]),float(v[1]),float(v[2])});dst.normals.push_back(normal);
            if(tri&&dst.vertices.size()==start+3)break;
        }
        dst.indices.insert(dst.indices.end(),{start,start+1,start+2});
        dst.corner_uv.insert(dst.corner_uv.end(),{uv(0,0),uv(1,0),uv(1,1)});
        if(!tri){
            dst.indices.insert(dst.indices.end(),{start,start+2,start+3});
            dst.corner_uv.insert(dst.corner_uv.end(),{uv(0,0),uv(1,1),uv(0,1)});
        }
    }
    // Tapered solids and bevelled rectangular beams in a right-handed local frame.
    void solid(V a,V b,double x,double z,double taper,Paint color,bool round){
        V axis=c::normal(c::sub(b,a));
        V right=c::normal(c::cross(axis,std::abs(axis[2])<.95?V{0,0,1}:V{1,0,0}));
        V depth=c::cross(right,axis);
        const unsigned steps=round?(6u>>lod):(4u>>lod);
        const unsigned n=4*steps;
        auto point=[&](unsigned i){
            i%=n;
            double angle=round?2*c::pi*i/n:c::pi*.5*(i/steps+double(i%steps)/std::max(1u,steps-1));
            double u=std::cos(angle),v=std::sin(angle);
            if(!round){
                double sx=(i/steps==0||i/steps==3)?1:-1,sz=(i/steps<2)?1:-1;
                auto bevel=steps==1?0:.12*std::min(x,z);
                u=sx*(x-bevel)+u*bevel;v=sz*(z-bevel)+v*bevel;
            }else{u*=x;v*=z;}
            return c::add(c::mul(right,u),c::mul(depth,v));
        };
        for(unsigned i=0;i<n;i++){
            auto p=point(i),q=point(i+1);
            auto l=c::add(a,p),r=c::add(a,q),s=c::add(b,c::mul(p,taper)),t=c::add(b,c::mul(q,taper));
            face(l,s,t,r,color);face(a,l,r,r,color,true);face(b,t,s,s,color,true);
        }
    }
    void box(double x,double y,double z,double w,double h,double depth,Paint color){
        solid({x,y-h*.5,z},{x,y+h*.5,z},w*.5,depth*.5,1,color,false);
    }
    void tube(V a,V b,double r,double r2,Paint color){solid(a,b,r,r,r2/r,color,true);}
    void beam(V a,V b,double w,double d,Paint color){solid(a,b,w*.5,d*.5,1,color,false);}
    void ball(V center,V radii,Paint shade){
        auto mesh=c::mesh_lod_parametric(12u>>lod,20u>>lod,[&](double x,double y,double z)->V{
            return {x*radii[0],y*radii[1],z*radii[2]};});
        auto start=unsigned(dst.vertices.size());
        for(auto v:mesh.vertices)dst.vertices.push_back({float(v[0]+center[0]),float(v[1]+center[1]),float(v[2]+center[2])});
        for(auto n:mesh.normals)dst.normals.push_back(n);
        for(auto i:mesh.indices)dst.indices.push_back(start+i);
        for(auto t:mesh.corner_uv)dst.corner_uv.push_back({((shade%4)+.13f+.74f*std::min(t[0],1.f))*.25f,
                                                         ((shade/4)+.13f+.74f*t[1])*.25f});
    }
    void build(Type t){
        const double s=.86+.18*style+.10*random(0);
        switch(t){
        case Type::Oak:
            tube({0,0,0},{0,2.6,0},.26,.13,Bark);
            for(unsigned i=0;i<6;i++){
                double a=i*2.4,r=(.70+.3*random(i))*s;
                V p{r*std::cos(a),2.65+.8*random(i+1),r*std::sin(a)};
                tube({0,1.35+.1*i,0},p,.11,.046,Bark);
                ball(p,{.96,.76,.88},i%3?Leaf:Lime);
            }
            ball({0,3.9,0},{1.04,.85,.98},Leaf);break;
        case Type::Pine:
            tube({0,0,0},{0,4.1,0},.21,.075,Bark);
            for(int i=0;i<5;i++)tube({0,.7+.68*i,0},{0,2.64+.61*i,0},(1.35-.19*i)*s,.02,i%2?Leaf:Lime);
            break;
        case Type::Grass:case Type::Fern:
            for(int i=0;i<(t==Type::Grass?19:10);i++){
                double a=i*2.4,r=.08+random(i)*.25,dx=std::cos(a),dz=std::sin(a);
                V root{r*dx,0,r*dz},tip{dx*.52,(.25+.48*random(i+10))*s,dz*.52};
                tube(root,tip,.024,.003,i%2?Leaf:Lime);
                if(t==Type::Fern)for(int k=1;k<5;k++){
                    V mid=c::add(root,c::mul(c::sub(tip,root),k*.18));
                    for(int j:{-1,1})tube(mid,c::add(mid,{-.12*j*dz+.05*dx,.06,.12*j*dx+.05*dz}),.036,.003,k%2?Leaf:Lime);
                }
            }break;
        case Type::Boulder:case Type::Material:case Type::Texture:
            if(t==Type::Boulder){
                ball({0,.5,0},{.94*s,.64,.76},Rock);ball({.52,.35,.43},{.56,.38,.42},Rock);
            }else if(t==Type::Material)ball({0,.65,0},{.65,.65,.65},White);
            else box(0,.5,0,1,1,.04,White);
            break;
        case Type::Crystal:case Type::Collectible:
            for(int i=0;i<(t==Type::Crystal?5:1);i++){
                double a=i*2.4,h=(.7+random(i))*s;
                V end{i?.46*std::cos(a):0,h,i?.46*std::sin(a):0};
                tube({0,0,0},end,.2,.16,t==Type::Crystal?Aqua:Gold);
                tube(end,c::add(end,{0,.35,0}),.16,.005,t==Type::Crystal?Glass:Light);
            }break;
        case Type::Mushroom:
            tube({0,0,0},{.05,.5,0},.12,.07,Cream);ball({.05,.52,0},{.37*s,.2,.37*s},Red);
            for(int i=0;i<5;i++)ball({.05+.2*std::cos(2.*i),.68,.2*std::sin(2.*i)},{.045,.025,.045},Cream);
            break;
        case Type::Log:
            tube({-1,.26,0},{1,.26,0},.26,.21,Bark);tube({.1,.31,0},{.44,.74,.1},.09,.06,Bark);
            for(int k:{-1,1})tube({1.*k,.26,0},{1.01*k,.26,0},.19,.19,Cream);
            break;
        case Type::Cabin:
            box(0,1.35,0,4,2.7,3,Clay);box(0,1,.0+1.52,.9,2,.09,Bark);
            for(int j:{-1,1}){
                beam({j*2.34,2.62,0},{0,4,0},.21,3.68,Dark);
                box(1.24*j,1.5,1.54,.82,.94,.1,Glass);
                box(1.24*j,1.5,1.6,.055,.94,.05,Cream);
                box(1.24*j,1.5,1.6,.82,.055,.05,Cream);
            }
            for(int j=0;j<10;j++)box(0,2.74+.12*j,0,4-.38*j,.125,3,Bark);
            box(-1.12,3.55,-.77,.45,1.6,.52,Rock);break;
        case Type::Tower:
            tube({0,0,0},{0,5.6,0},1.55,1.24,Rock);tube({0,5.5,0},{0,5.91,0},1.72,1.72,Dark);
            for(int i=0;i<10;i++){double a=i*c::pi/5;box(1.35*std::cos(a),6.14,1.35*std::sin(a),.48,.46,.48,Rock);}
            box(0,1,1.47,.92,2,.18,Bark);break;
        case Type::Bridge:
            for(int i=-6;i<=6;i++)box(i*.5,1,0,.48,.24,2.55,Bark);
            for(int j:{-1,1}){
                box(0,1.95,1.17*j,6.6,.13,.13,Cream);box(0,.77,1.07*j,6.5,.24,.21,Dark);
                for(int i=-2;i<=2;i++)box(i*1.5,1.02,1.17*j,.14,2.04,.14,Bark);
            }break;
        case Type::Column:
            tube({0,0,0},{0,3.1,0},.48,.35,Rock);
            for(double h:{.16,2.94}){box(0,h,0,1.2,.32,1.2,Cream);tube({0,h-.18,0},{0,h+.18,0},.57,.57,Rock);}
            break;
        case Type::Road:
            box(0,.105,0,6,.21,8,Dark);
            for(int j:{-1,1})box(j*2.79,.22,0,.12,.02,8,White);
            for(int i=-1;i<=1;i++)box(0,.22,i*2.75,.12,.02,1.5,Gold);
            break;
        case Type::Ramp:
            beam({-2,.1,0},{2,1.47,0},.19,2.8,Steel);
            for(int j:{-1,1}){box(1.88,.69,j*1.23,.2,1.38,.22,Dark);beam({-2,.21,1.35*j},{2,1.58,1.35*j},.09,.09,Gold);}
            break;
        case Type::Sign:
            tube({0,0,0},{0,2.3,0},.054,.054,Steel);
            box(0,2.04,0,1.54,.68,.1,Blue);box(0,2.04,.065,.96,.08,.04,White);
            for(int j:{-1,1})beam({.14,2.04+.22*j,.07},{.5,2.04,.07},.08,.04,White);
            break;
        case Type::Checkpoint:
            for(int j:{-1,1})box(j*2.5,2,0,.24,4,.28,Blue);
            box(0,4,0,5.36,.6,.34,White);
            for(int i=0;i<16;i++)box((i-7.5)*.32,3.85+.30*(i%2),.18,.32,.3,.04,Dark);
            break;
        case Type::Fence:
            for(int i=-2;i<=2;i++)box(i, .76,0,.16,1.52,.16,Bark);
            for(double h:{.46,1.12})box(0,h,.11,4.35,.17,.1,Cream);
            break;
        case Type::Bench:
            for(int j:{-1,1})for(int k:{-1,1})box(.76*j,.255,k*.22,.1,.51,.1,Dark);
            for(int i=-1;i<=1;i++)box(0,.52,.21*i,2,.115,.19,Bark);
            for(int i:{-1,1})box(.76*i,.8,-.32,.08,.72,.08,Dark);
            for(double y:{.79,1.03})box(0,y,-.27,2,.19,.1,Cream);
            break;
        default:build_other(t,s);break;
        }
    }
    void build_other(Type,double);
};
inline void Assembly::build_other(Type t,double s){
    switch(t){
    case Type::Rover:case Type::Sheet:
        box(0,.66,0,3.5,.55,1.6,t==Type::Rover?Blue:Gold);
        box(-.32,1.13,0,1.83,.58,1.42,Glass);box(-.32,1.47,0,1.96,.14,1.56,Dark);
        for(int j:{-1,1}){
            for(int k:{-1,1}){
                tube({1.14*j,.46,.76*k},{1.14*j,.46,1.08*k},.46,.46,Tyre);
                tube({1.14*j,.46,1.08*k},{1.14*j,.46,1.12*k},.23,.23,Steel);
            }
            box(1.78,.77,j*.57,.08,.19,.26,Light);box(-1.78,.77,j*.57,.08,.19,.22,Red);
            box(-.45,1.15,j*.73,.105,.58,.06,Dark);
        }
        if(t==Type::Sheet)box(0,1.68,0,.65,.23,.27,Red);
        break;
    case Type::Crate:
        box(0,.59,0,1.14,1.14,1.14,Bark);
        for(int j:{-1,1})for(int k:{-1,1}){
            box(.555*j,.59,.555*k,.11,1.18,.11,Cream);
            box(0,.59+.535*j,.565*k,1.18,.11,.09,Cream);
            beam({-.49,.59-.49*j,.595*k},{.49,.59+.49*j,.595*k},.08,.06,Cream);
        }break;
    case Type::Toolbox:
        box(0,.145,0,.64,.29,.32,Red);box(0,.32,0,.66,.085,.34,Dark);
        for(int j:{-1,1}){box(.2*j,.265,.166,.065,.12,.023,Steel);box(.13*j,.41,0,.036,.12,.05,Dark);}
        box(0,.47,0,.285,.04,.06,Dark);break;
    case Type::Door:
        box(0,1.1,0,1.12,2.2,.11,Bark);
        for(int j:{-1,1})box(.36*j,1.1,.06,.31,1.88,.04,Clay);
        ball({.41,1.03,.145},{.061,.061,.061},Gold);break;
    case Type::Barrier:
        solid({0,.04,0},{0,.92,0},1.51,.44,.7,Rock,false);
        for(int i=-2;i<=2;i++)box(i*.45,.96,0,.45,.12,.61,(i%2)?White:Red);
        break;
    case Type::Platform:
        box(0,.2,0,2.7,.4,1.6,Dark);box(0,.43,0,2.55,.06,1.55,Steel);
        for(int i=-3;i<=3;i++)box(.36*i,.23,.81,.24,.19,.032,i%2?Gold:Tyre);
        break;
    case Type::Hazard:
        box(0,.09,0,2,.18,1.5,Red);
        for(int j=-2;j<=2;j++)for(int i=-1;i<=1;i++)tube({j*.38,.15,i*.46},{j*.38,.77*s,i*.46},.155,.008,Steel);
        break;
    case Type::Lamp:
        tube({0,0,0},{0,.25,0},.32,.23,Dark);tube({0,.2,0},{0,3.35,0},.095,.061,Steel);
        beam({0,3.1,0},{.96,3.54,0},.09,.11,Dark);
        tube({.96,3.43,0},{.96,3.61,0},.38,.14,Dark);ball({.96,3.4,0},{.23,.13,.23},Light);break;
    case Type::Sprite:
        ball({0,.51,0},{.52,.51,.44},Gold);
        for(int j:{-1,1}){ball({.2*j,.58,.39},{.095,.15,.07},Dark);tube({.34*j,.79,0},{.5*j,1.22,0},.1,.016,Clay);}
        break;
    case Type::Particles:
        tube({0,0,0},{0,.19,0},.37,.28,Dark);
        for(int i=0;i<16;i++)ball({random(i)-.5,.32+1.42*random(i+21),random(i+9)-.5},{.04,.04,.04},i%2?Gold:Light);
        break;
    case Type::Animation:
        tube({0,0,0},{0,1.4,0},.15,.12,Steel);
        for(int j=0;j<4;j++){double a=j*c::pi/2;
            beam({0,1.44,0},{1.25*std::cos(a),1.44,1.25*std::sin(a)},.14,.17,Blue);}
        ball({0,1.44,0},{.24,.18,.24},Gold);break;
    case Type::Camera:
        box(0,1.56,0,.68,.52,.62,Dark);tube({0,1.54,.28},{0,1.54,.64},.23,.27,Steel);
        tube({0,1.54,.63},{0,1.54,.65},.2,.2,Glass);
        for(int i=0;i<3;i++)tube({0,1.36,0},{.78*std::cos(i*2.094),0,.78*std::sin(i*2.094)},.047,.033,Dark);
        break;
    case Type::Simulation:
        for(int j:{-1,1})box(j*.74,1,0,.12,2,.25,Bark);
        box(0,2.05,0,1.68,.15,.24,Steel);tube({0,2,0},{0,.5,0},.02,.02,Dark);
        ball({0,.5,0},{.24,.24,.24},Gold);break;
    case Type::Sound:
        box(0,.6,0,.68,1.2,.46,Dark);
        for(double h:{.36,.9}){tube({0,h,.24},{0,h,.3},.236,.19,Steel);ball({0,h,.29},{.12,.07,.09},Tyre);}
        break;
    default:throw Error("unhandled type");
    }
}
inline c::Mesh assemble(Type type,Id seed,const modes::prompt::Recipe& plan,std::stop_token token){
    c::Mesh mesh;
    auto style=plan.control.values[0];
    for(unsigned i=0;i<3;i++){
        active(token);auto& l=mesh.lod[i];Assembly{l,i,seed,style}.build(type);
        // Apply the same seeded proportion change at every level.
        Id state=seed+133;float stretch=float(.96+.06*style+.02*c::random01(state));
        for(auto& v:l.vertices)v[1]*=stretch;
        for(auto& n:l.normals)n=in::normalise({n[0],n[1]/stretch,n[2]});
    }
    mesh.ok=true;return mesh;
}
inline void palette(c::Material& m){
    for(unsigned y=0;y<m.height;y++)for(unsigned x=0;x<m.width;x++){
        auto p=y*m.width+x;
        unsigned slot=unsigned((3-y*4/m.height)*4+x*4/m.width);
        for(unsigned k=0;k<3;k++){
            float base=in::linear(colors[slot]>>(16-8*k));
            auto& v=m.base_color[p*3+k];v=std::clamp(base*(.53f+.96f*v),0.f,1.f);
        }
        bool metal=slot==Steel||slot==Gold;
        m.metallic[p]=metal?.92f:0;
        m.roughness[p]=std::clamp(m.roughness[p]*.35f+(metal?.13f:slot==Glass?.04f:.45f),.05f,1.f);
    }
}
inline void paint(c::Material& m,Type t){if(t!=Type::Material&&t!=Type::Texture)palette(m);}
} // namespace mtb::asset_core::categories
