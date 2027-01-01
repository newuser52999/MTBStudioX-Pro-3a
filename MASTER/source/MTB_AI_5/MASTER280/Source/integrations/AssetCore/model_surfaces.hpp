#pragma once
// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#include "categories.hpp"
namespace mtb::asset_core::models {
namespace cat=categories;
namespace in=inputs;
namespace m=modes;
namespace c=m::c;
using V=c::V3;
using UV=in::UV;
using Paint=cat::Paint;
constexpr double tau=2*c::pi;
inline double length(V v){return std::hypot(v[0],v[1],v[2]);}
inline V unit(V v){return in::wide(in::normalise(v));}
inline V spin(V v,V axis,double angle){
    auto s=std::sin(angle),k=std::cos(angle);
    return c::add(c::add(c::mul(v,k),c::mul(c::cross(axis,v),s)),c::mul(axis,c::dot(axis,v)*(1-k)));
}
enum class Form {Vessel,Turbine,Bolt,Nut,Coil,Knot,Wheel,Canister,Count};
struct Label {Form id;const char* name;const char* material;};
inline constexpr std::array<Label,8> forms{{
    {Form::Vessel,"vessel","stone"},{Form::Turbine,"turbine","metal"},
    {Form::Bolt,"bolt","metal"},{Form::Nut,"nut","metal"},
    {Form::Coil,"coil","metal"},{Form::Knot,"knot","metal"},
    {Form::Wheel,"wheel","metal"},{Form::Canister,"canister","metal"}
}};
inline const Label& describe(Form id){
    require(unsigned(id)<forms.size(),"unknown model");return forms[unsigned(id)];
}
inline Form parse(std::string_view name){
    for(auto& d:forms)if(name==d.name)return d.id;
    throw Error("unknown model, see --models");
}
struct Rail{
    std::vector<V> center;
    std::vector<double> radius;
    bool loop=false;
};
// Parallel transport avoids a Frenet frame flip on straight runs or inflections.
struct Frame {V tangent,normal,binormal;};
inline std::vector<Frame> frames(const Rail& rail){
    auto& p=rail.center;auto n=p.size();
    require(n>=(rail.loop?4u:2u)&&n<=2048&&rail.radius.size()==n,"rail layout");
    std::vector<double> arc(n);std::vector<Frame> f(n);
    for(size_t i=0;i<n;i++){
        require(rail.radius[i]>1e-5&&rail.radius[i]<=1000,"rail radius");
        for(double v:p[i])require(std::abs(v)<1e4,"rail point");
        if(i){
            auto d=length(c::sub(p[i],p[i-1]));require(d>1e-6,"duplicate point");arc[i]=arc[i-1]+d;
        }
    }
    auto transport=[](V a,V b,V v){
        auto axis=c::cross(a,b);double s=length(axis),d=c::dot(a,b);
        require(d>-.999999,"rail reverses");
        if(s>1e-9)v=spin(v,c::mul(axis,1/s),std::atan2(s,d));
        return unit(c::sub(v,c::mul(b,c::dot(v,b))));
    };
    for(size_t i=0;i<n;i++){
        V prev{},next{};
        if(i||rail.loop)prev=unit(c::sub(p[i],p[(i+n-1)%n]));
        if(i+1<n||rail.loop)next=unit(c::sub(p[(i+1)%n],p[i]));
        auto t=f[i].tangent=unit(c::add(prev,next));
        f[i].normal=i?transport(f[i-1].tangent,t,f[i-1].normal):
            unit(c::cross(t,std::abs(t[2])<.85?V{0,0,1}:V{1,0,0}));
    }
    if(rail.loop){
        auto& start=f.front();auto back=transport(f.back().tangent,start.tangent,f.back().normal);
        auto angle=std::atan2(c::dot(start.tangent,c::cross(back,start.normal)),c::dot(back,start.normal));
        auto total=arc.back()+length(c::sub(p.front(),p.back()));
        for(size_t i=1;i<n;i++)f[i].normal=spin(f[i].normal,f[i].tangent,angle*arc[i]/total);
    }
    for(auto& frame:f)frame.binormal=unit(c::cross(frame.tangent,frame.normal));
    return f;
}
struct Builder{
    c::MeshLod& mesh;
    std::stop_token token;
    // The last U column reuses the first column's positions with separate UVs.
    // Open ends have separate cap vertices for the discontinuous normal.
    template<class Surface> void patch(unsigned cols,unsigned rows,bool loop,Paint shade,Surface sample){
        active(token);require(cols>=3&&cols<=512&&rows>=(loop?3u:2u)&&rows<=2048,"patch size");
        auto base=unsigned(mesh.vertices.size());
        require(base+cols*rows+2*(cols+1)<=50000&&mesh.indices.size()+size_t(6)*cols*rows<=120000,"model budget");
        auto index=[&](unsigned i,unsigned j){return base+(j%rows)*cols+i%cols;};
        auto point=[&](unsigned q){return in::wide(mesh.vertices[q]);};
        auto uv=[&](double u,double v)->UV{
            return {float(((shade%4)+.09+.82*u)/4),float(((shade/4)+.09+.82*v)/4)};
        };
        auto push=[&](V p){
            for(auto x:p)require(std::abs(x)<=1e5,"point range");
            mesh.vertices.push_back({float(p[0]),float(p[1]),float(p[2])});
        };
        for(unsigned j=0;j<rows;j++){
            active(token);
            for(unsigned i=0;i<cols;i++)push(sample(tau*i/cols,j));
        }
        std::vector<V> sums(cols*rows);
        auto tri=[&](unsigned a,unsigned b,unsigned d,UV u,UV v,UV w,bool wall=true){
            auto x=c::sub(point(b),point(a)),y=c::sub(point(d),point(a));
            auto n=unit(c::cross(x,y));
            if(wall){
                auto add=[&](unsigned k,V e,V g){
                    double angle=std::atan2(length(c::cross(e,g)),c::dot(e,g));
                    sums[k-base]=c::add(sums[k-base],c::mul(n,angle));
                };
                add(a,x,y);add(b,c::mul(x,-1),c::sub(y,x));add(d,c::mul(y,-1),c::sub(x,y));
            }
            mesh.indices.insert(mesh.indices.end(),{a,b,d});
            mesh.corner_uv.insert(mesh.corner_uv.end(),{u,v,w});
        };
        unsigned bands=loop?rows:rows-1;
        for(unsigned j=0;j<bands;j++){
            active(token);
            for(unsigned i=0;i<cols;i++){
                auto a=index(i,j),b=index(i+1,j),d=index(i+1,j+1),e=index(i,j+1);
                double x=double(i)/cols,y=double(i+1)/cols,v=double(j)/bands,w=double(j+1)/bands;
                auto A=uv(x,v),B=uv(y,v),D=uv(y,w),E=uv(x,w);
                if(c::prefer_other_diagonal(point(a),point(b),point(d),point(e))){
                    tri(a,b,e,A,B,E);tri(b,d,e,B,D,E);
                }else{tri(a,b,d,A,B,D);tri(a,d,e,A,D,E);}
            }
        }
        for(auto n:sums)mesh.normals.push_back(in::normalise(n));
        if(!loop)for(int end=0;end<2;end++){
            V center{};unsigned start=unsigned(mesh.vertices.size()),row=end?rows-1:0;
            for(unsigned i=0;i<cols;i++){auto p=point(index(i,row));push(p);center=c::add(center,p);}
            center=c::mul(center,1./cols);push(center);
            auto n=unit(c::cross(c::sub(point(start),center),c::sub(point(start+1),center)));
            auto normal=in::normalise(c::mul(n,end?1:-1));
            for(unsigned i=0;i<=cols;i++)mesh.normals.push_back(normal);
            auto polar=[&](double a){return uv(.5+.49*std::cos(a),.5+.49*std::sin(a));};
            for(unsigned i=0;i<cols;i++){
                auto a=start+i,b=start+(i+1)%cols;
                auto u=polar(tau*i/cols),v=polar(tau*(i+1)/cols);
                if(!end){std::swap(a,b);std::swap(u,v);}
                tri(start+cols,a,b,uv(.5,.5),u,v,false);
            }
        }
    }
    void tube(const Rail& path,unsigned sides,Paint shade){
        auto f=frames(path);
        patch(sides,unsigned(f.size()),path.loop,shade,[&](double a,unsigned j){
            auto v=c::add(c::mul(f[j].normal,std::cos(a)),c::mul(f[j].binormal,std::sin(a)));
            return c::add(path.center[j],c::mul(v,path.radius[j]));
        });
    }
    using Profile=std::vector<std::array<double,2>>; // radius, height
    void turn(unsigned sides,Profile p,bool closed,Paint shade,double lobes=0,double depth=0,double twist=0){
        patch(sides,unsigned(p.size()),closed,shade,[&](double a,unsigned j){
            auto [r,y]=p[j];r*=1+depth*std::cos(lobes*(a+y*twist));
            return V{r*std::cos(a),y,-r*std::sin(a)};
        });
    }
    void rim(unsigned sides,double inner,double outer,double y,double h,double bevel,Paint shade){
        double a=y-h,b=y+h,r=bevel;
        turn(sides,{{inner+r,a},{outer-r,a},{outer,a+r},{outer,b-r},
                    {outer-r,b},{inner+r,b},{inner,b-r},{inner,a+r}},true,shade);
    }
};
inline double hex_radius(double a){
    return 1/std::cos(std::remainder(a,tau/6));
}
inline void build(Builder& b,unsigned level,Form id,double style,double change){
    using namespace cat;
    unsigned n=96u>>level,k=24u>>level;
    double phase=change*tau;
    auto radial=[](double a,double r,double h){return V{r*std::cos(a),h,-r*std::sin(a)};};
    switch(id){
    case Form::Vessel:{
        Builder::Profile p;
        auto width=[&](double v){return .28+.34*std::pow(std::sin(c::pi*std::pow(v,.68)),2)+
            (.075+.035*style)*std::cos(tau*v)+.05*std::cos(tau*v*2);};
        for(unsigned j=0;j<=k*2;j++){double v=double(j)/(k*2);p.push_back({width(v),1.8*v});}
        for(int j=int(k*2);j>=1;j--){double v=double(j)/(k*2);p.push_back({width(v)-.063,1.8*v});}
        b.turn(n,p,false,Aqua,8,.047,.24+.34*change);
        b.rim(n,width(1)-.086,width(1)+.031,1.8,.03,.009,Gold);
        b.rim(n,.28,width(0)+.045,.046,.044,.012,Gold);
        break;}
    case Form::Turbine:
    case Form::Wheel:{
        bool wheel=id==Form::Wheel;
        b.rim(n,.10,.30,0,.20,.032,Steel);
        b.rim(n,.102,.23,.206,.03,.011,Gold);
        b.rim(n,.89,.955,0,.19,.017,Steel);
        b.rim(n,.88,.964,.19,.017,.007,Gold);
        unsigned count=wheel?7:15;
        for(unsigned i=0;i<count;i++){
            auto rows=k/2+2;
            b.patch(k,rows,false,wheel?Steel:Blue,[&](double t,unsigned j){
                double x=double(j)/(rows-1);
                double a=tau*i/count+(.22+.12*change)*x*x;
                double w=wheel?.072:.024;
                double tilt=wheel?.12:(.14+.86*x);
                double u=w*std::cos(t),v=(wheel?.084:.15)*std::sin(t);
                double z=u*std::cos(tilt)-v*std::sin(tilt),y=u*std::sin(tilt)+v*std::cos(tilt);
                return c::add(radial(a,.265+.66*x,y+.032*std::sin(c::pi*x)),radial(a+tau/4,z,0));
            });
        }
        if(wheel){
            b.turn(n,{{.942,-.18},{.99,-.23},{1.115,-.22},{1.16,-.16},{1.16,-.08},{1.135,-.068},
              {1.16,-.055},{1.16,.055},{1.135,.068},{1.16,.08},{1.16,.16},{1.115,.22},{.99,.23},{.942,.18}},true,Tyre,12,.003);
        }
        for(int i=0;i<6;i++){
            auto a=tau*i/6;
            b.tube({{radial(a,.177,.229),radial(a,.177,.254)},{.024,.024}},6,Dark);
        }
        break;}
    case Form::Bolt:{
        unsigned rows=k*5+1;
        b.patch(n,rows,false,Steel,[&](double a,unsigned j){
            double v=double(j)/(rows-1);
            double envelope=std::clamp(std::min(v*25,(1-v)*10),0.,1.);
            return radial(a,.302+.04*envelope*std::cos(9*tau*v-a+phase),v*1.55);
        });
        b.rim(n,.295,.53,1.51,.056,.013,Dark);
        b.patch(n,4,false,Steel,[&](double a,unsigned j){
            constexpr double y[]={1.54,1.57,1.83,1.86};
            return radial(a,(j==0||j==3?.397:.431)*hex_radius(a),y[j]);
        });break;}
    case Form::Nut:{
        unsigned rows=k*2+1;
        b.patch(n,rows+4,true,Steel,[&](double a,unsigned j){
            if(j<4){
                constexpr double y[]={0,.062,.578,.64};
                return radial(a,(j==0||j==3?.477:.54)*hex_radius(a),y[j]);
            }
            double v=1-double(j-4)/(rows-1);
            return radial(a,.347+.026*std::cos(3.7*tau*v-a+phase),.64*v);
        });break;}
    case Form::Knot:
    case Form::Coil:{
        Rail path;path.loop=id==Form::Knot;unsigned steps=n*3;
        for(unsigned i=0;i<steps+unsigned(!path.loop);i++){
            double t=tau*i/steps;
            auto p=path.loop?radial(2*t,.77+.32*std::cos(3*t),.51*std::sin(3*t)):
                radial(5*t+phase,.54,(1.8+.45*style)*i/steps);
            path.center.push_back(p);path.radius.push_back(path.loop?.146+.017*std::cos(6*t+phase):.112);
        }
        b.tube(path,k,path.loop?Gold:Red);break;}
    case Form::Canister:{
        double h=1.22+.23*change;
        b.turn(n,{{.44,0},{.49,.042},{.5,.09},{.5,h},{.49,h+.07},{.46,h+.105},
                  {.29,h+.20},{.26,h+.23},{.26,h+.32}},false,Blue);
        b.turn(n,{{.286,h+.30},{.305,h+.32},{.305,h+.52},{.28,h+.55}},false,Dark,12,.019);
        for(auto y:{.13,h-.075})b.rim(n,.474,.525,y,.045,.014,Steel);
        b.rim(n,.241,.285,h+.273,.024,.007,Gold);
        b.rim(n,.17,.234,h+.549,.011,.004,Steel);
        break;}
    default:throw Error("unknown form");
    }
}
inline c::Mesh surface(Form id,Id seed,const m::prompt::Recipe& plan,std::stop_token token={}){
    describe(id);c::Mesh mesh;double phase=c::random01(seed);
    for(unsigned level=0;level<3;level++){
        Builder builder{mesh.lod[level],token};build(builder,level,id,plan.control.values[0],phase);
    }
    mesh.ok=true;return mesh;
}
} // namespace mtb::asset_core::models
