#pragma once
// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#include "models.hpp"
namespace mtb::asset_core::materials {
namespace m=modes;
namespace c=modes::c;
namespace in=inputs;
using RGB=std::array<unsigned char,3>;
using V=c::V3;
enum class Type {Marble,Concrete,Terrazzo,Brick,Oak,Walnut,Parquet,Endgrain,Steel,Copper,Rust,Enamel,Denim,Canvas,Carbon,Quilt,Count};
struct Spec {Type type;const char* name;const char* base;unsigned dark,light;double roughness,relief;};
inline constexpr std::array<Spec,16> catalog{{
 {Type::Marble,"marble","stone",0x44505f,0xf1ece0,.22,.003},
 {Type::Concrete,"concrete","stone",0x555453,0xc8c0ae,.86,.015},
 {Type::Terrazzo,"terrazzo","stone",0x283035,0xbab9aa,.31,.004},
 {Type::Brick,"brick","stone",0x793727,0xde9460,.87,.024},
 {Type::Oak,"oak","wood",0x643411,0xe3b675,.49,.010},
 {Type::Walnut,"walnut","wood",0x331915,0xb67546,.38,.008},
 {Type::Parquet,"parquet","wood",0x5a2e14,0xd99954,.45,.012},
 {Type::Endgrain,"endgrain","wood",0x81461f,0xf5d599,.61,.012},
 {Type::Steel,"steel","metal",0x6a757d,0xc7cfd5,.27,.0015},
 {Type::Copper,"copper","metal",0x954927,0xf8b580,.33,.009},
 {Type::Rust,"rust","metal",0x47494f,0xadb4b7,.39,.015},
 {Type::Enamel,"enamel","metal",0x0e4159,0x258c9a,.27,.017},
 {Type::Denim,"denim","fabric",0x112847,0x739bbc,.83,.006},
 {Type::Canvas,"canvas","fabric",0x79644d,0xe1cfa7,.92,.009},
 {Type::Carbon,"carbon","fabric",0x111519,0x646e7a,.29,.003},
 {Type::Quilt,"quilt","fabric",0x502c33,0xb6665c,.70,.032}
}};
inline const Spec& describe(Type t){
    require(unsigned(t)<catalog.size(),"invalid surface");return catalog[unsigned(t)];
}
inline Type parse(std::string_view name){
    for(auto& d:catalog)if(name==d.name)return d.type;
    throw Error("unknown surface, see --surfaces");
}
inline double frac(double x){return x-std::floor(x);}
inline double sat(double x){return std::clamp(x,0.,1.);}
inline double fade(double a,double b,double t){return c::smooth(sat((t-a)/(b-a)));}
inline double border(double a){return .5-std::abs(frac(a)-.5);}
inline V rgb(unsigned s){
    static const auto table=[]{
        std::array<double,256> a{};
        for(unsigned i=0;i<256;i++)a[i]=in::linear(i);
        return a;
    }();
    return {table[(s>>16)&255],table[(s>>8)&255],table[s&255]};
}
inline V blend(V a,V b,double t){return c::add(a,c::mul(c::sub(b,a),sat(t)));}
struct Surface {V color;double z,rough,metal;};
struct Guide {double macro,rough,ao,light;};
inline Guide interpolate(const c::Material& mat,double u,double v){
    auto n=unsigned(mat.width)-1;
    auto x=unsigned(u*n),y=unsigned(v*n);
    auto sample=[&](const auto& map,unsigned channels=1){
        auto get=[&](unsigned i,unsigned j){return map[(j*(n+1)+i)*channels];};
        return c::mix(c::mix(get(x,y),get(x+1,y),u*n-x),c::mix(get(x,y+1),get(x+1,y+1),u*n-x),v*n-y);
    };
    return {sample(mat.height_map),sample(mat.roughness),sample(mat.occlusion),sample(mat.base_color,3)};
}
struct Pattern {
    const Spec& spec;
    Id seed;
    unsigned size;
    double wear;
    double detail;
    double cycle(double f)const{return c::band_weight(f/double(size-1));}
    Surface operator()(double u,double v,Guide g)const{
        const double tau=2*c::pi;
        const auto noise=[&](unsigned x,unsigned y,unsigned salt){
            double w=cycle(std::max(x,y));return w==0?.5:.5+w*(c::tile_noise(u,v,x,y,seed+salt)-.5);
        };
        const double a=noise(4,4,3),b=noise(13,13,4),d=noise(39,39,42);
        const double f=.50*a+.28*b+.14*d+.08*noise(99,99,61);
        const double fine=.55*noise(117,117,90)+.30*noise(351,351,96)+.15*noise(969,969,123);
        const double grit=(fine-.5)*(.5+detail),age=f+.18*(d-.5)+.10*grit;
        const double pitch=1./(size-1);
        auto dark=rgb(spec.dark),light=rgb(spec.light);
        double tone=.5,z=.5,rough=spec.roughness,metal=0;
        using enum Type;
        switch(spec.type){
        case Marble:{
            double s=3*u+2*v+2.2*f+.28*d+.10*grit;
            double veins=1-fade(.004,.062+pitch*5,border(s));
            double filament=1-fade(.002,.016+pitch*8,border(2*s+b+.22*d));
            tone=.75+.22*a-.69*veins-.29*filament+.06*grit;
            z=.5-.14*veins-.09*filament+.03*grit;rough+=.14*veins;break;}
        case Concrete:{
            double pore=fade(.69,.90,noise(91,91,922)+grit*.52);
            tone=.19+.59*f+.13*d+.62*grit-.31*pore;
            z=.38+.25*f+.27*grit-.23*pore;break;}
        case Terrazzo:{
            constexpr unsigned chips[]={0x2c4141,0x757e68,0xe2ab75,0x964732,0xefe4c6,0x313034};
            constexpr int cells=17;
            int x=int(u*cells),y=int(v*cells);
            double first=10,second=10,key=0;
            for(int j=y-1;j<=y+1;j++)for(int i=x-1;i<=x+1;i++){
                auto h=[&](int k){return c::hash2(c::wrap(i,cells),c::wrap(j,cells),seed+k);};
                double dx=u*cells-i-.13-.74*h(31),dy=v*cells-j-.13-.74*h(47);
                double distance=dx*dx+dy*dy;
                if(distance<first){second=first;first=distance;key=h(62);}else second=std::min(second,distance);
            }
            double edge=std::min(second-first,.13+.23*key-first);
            double chip=fade(.028,.065+pitch*cells,edge+.044*grit);
            dark=blend(dark,light,.20+.24*f+.14*grit);light=rgb(chips[std::min(5u,unsigned(key*6))]);
            tone=chip;z=.42+.092*chip+.052*grit;rough-=.08*chip;break;}
        case Brick:{
            double row=8*v,x=4*u+.5*(int(row)%2),y=frac(row);
            double cell=c::hash2(unsigned(x)%4,unsigned(row)%8,seed);
            double edge=std::min(2*border(x),border(y))+.023*(d-.5)+.018*grit;
            double mask=fade(.025,.068+pitch*4,edge);
            light=blend(dark,light,.14+.53*cell+.25*f+.25*grit);dark=blend(rgb(0x979284),rgb(0xcfc2ab),f+.35*grit);
            tone=mask;z=.17+mask*(.49+.15*cell)+grit*.15+.10*d;break;}
        case Oak:case Walnut:case Parquet:case Endgrain:{
            bool parquet=spec.type==Parquet,end=spec.type==Endgrain;
            double x=u,y=v,dye=0,seam=0;
            if(parquet){
                double tx=4*u,ty=4*v;
                if((int(tx)+int(ty))%2)std::swap(tx,ty);
                auto id=unsigned(tx)*3+unsigned(frac(tx)*3);
                dye=c::hash2(id%12,unsigned(ty)%4,seed+7)-.5;
                seam=1-fade(.014,.046+pitch*5,std::min(border(tx*3),3*border(ty)));
                x=frac(tx)/4;y=frac(ty)/4;
            }
            double warp=c::tile_noise(x,y,8,2,seed+91);
            double phase=12*x+2.9*warp+1.5*f+.29*d+.45*dye;
            if(spec.type==Walnut){
                auto radial=std::hypot(1.65*border(u-.32),.46*border(v-.56));
                phase=17*x+2.2*warp+.82*f+1.82*std::exp(-34*radial*radial)+.1*d;
                dye=.21*std::sin(tau*(5*x+.7*f));
            }
            if(end)phase=17*std::hypot(.5-border(u),.5-border(v))+.86*f+.20*d;
            double band=std::cos(tau*phase)*cycle(18);
            double ring=fade(.47,.99,band);
            double fiber=noise(172,8,13)-.5;
            tone=.29+.45*f+.27*warp-.34*ring+.31*fiber+.095*grit+.54*dye-.65*seam;
            z=.49+.08*f-.080*ring+.048*grit+.062*fiber-.29*seam;rough+=ring*.09+.12*seam;
            break;}
        case Steel:{
            double line=.48*noise(3,103,9)+.32*noise(6,251,11)+.20*noise(8,723,14);
            tone=.35+.30*f+.62*(line-.5);z=.25+.48*line+.034*grit;rough+=.21*(line-.5);metal=1;break;}
        case Copper:case Rust:{
            bool copper=spec.type==Copper;
            double oxidation=copper?age:.55*age+.19*noise(18,5,116)+.26*noise(64,64,55)+grit*.24;
            double coat=fade(.56-.32*wear,.68-.32*wear,oxidation);
            dark=blend(dark,light,.17+.58*a+.15*d+.34*grit);
            light=blend(rgb(copper?0x12413a:0x481b10),rgb(copper?0x68bca3:0xe17c32),.12+.76*b+.28*grit);
            tone=coat;metal=1-coat;rough=c::mix(.26,.83,coat);z=.33+.22*coat+.115*d+.22*grit*coat;break;}
        case Enamel:{
            double x=4*u,y=4*v,r=std::min(border(x),border(y));
            double recess=1-fade(.008,.026+pitch*2,r);
            double chip=1-fade(.02,.072,r+(.54-age)*wear*.52);
            double bolt=1-fade(.026,.035+pitch*2,std::hypot(border(x)-.085,border(y)-.085));
            dark=blend(dark,light,.45+.38*f+.05*grit);
            light=blend(rgb(0x565d60),rgb(0xc3c7be),.28+.5*d);
            metal=std::max(chip,bolt);tone=metal;z=.57-.33*recess-.052*chip+.145*bolt+.028*grit;
            rough+=metal*.18;break;}
        case Denim:case Canvas:case Carbon:{
            bool twill=spec.type!=Canvas;
            unsigned count=spec.type==Carbon?16:spec.type==Denim?32:24;
            double x=count*u,y=count*v;
            bool over=twill?((int(x)+int(y))%4<2):((int(x)+int(y))%2==0);
            double h=std::sin(c::pi*frac(over?x:y)),w=std::sin(c::pi*frac(over?y:x));
            double strand=cycle(count)*(h*(.79+.21*w)-.50);
            double thread=std::cos(tau*(over?x:y)*7)*cycle(count*7);
            tone=.43+.65*strand+.08*thread+(over?.14:-.14)*cycle(count)+.12*grit;
            z=.51+.45*strand+.04*thread+.07*grit;rough+=.08*strand;break;}
        case Quilt:{
            double x=(u+v)*4,y=(u-v)*4;
            double puff=std::sin(c::pi*frac(x))*std::sin(c::pi*frac(y));
            double seamDistance=std::min(border(x),border(y));
            double stitch=(1-fade(.01,.032+pitch*4,std::abs(seamDistance-.055)))*fade(.11,.30,border((x+y)*7))*cycle(56);
            tone=.22+.53*puff+.43*stitch+.22*grit;z=.23+.58*puff+.062*stitch+.078*grit;break;}
        default:throw Error("invalid surface");
        }
        auto color=blend(dark,light,tone);
        double luma=.91+.12*g.light+.08*g.macro;
        return {c::mul(color,luma),sat(.9*z+.1*g.macro),std::clamp(.92*rough+.08*g.rough+.055*grit,.05,1.),sat(metal)};
    }
};
} // namespace mtb::asset_core::materials
