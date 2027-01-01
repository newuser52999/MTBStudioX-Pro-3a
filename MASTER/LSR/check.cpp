#include <iostream>
#include <iomanip>
#include <sstream>
#include <syncstream>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include "render.cpp"
#include "model_input.hpp"
#include <filesystem>
int main(){
 using namespace mtb;
 namespace hm=mtb::ai::creative::h30;
 hm::Counters counts;
 hm::Scope scope(counts);
 lsr::Hit tangent;
 for(double offset:{std::nextafter(1.,2.),1.,std::nextafter(1.,0.)}){
  bool actual=lsr::intersect({{offset,0,3},{0,0,-1}},{{0,0,0},1,{}},0,5,tangent);
  assert(actual==(offset<=1));
 }
 assert(counts.guarded+counts.exact>=3 && !counts.rejected);
 // Exercise subnormal classification with the actual HM scope active.
 for(int e=-1074;e<=-1022;++e){
  const double radius=std::ldexp(1.0,e);
  const lsr::Sphere tiny{{},radius,{}};
  tangent.t=42;
  assert(!lsr::intersect({{-1,2*radius,0},{1,0,0}},tiny,0,2,tangent)&&tangent.t==42);
  assert(lsr::intersect({{-1,radius,0},{1,0,0}},tiny,0,2,tangent)&&tangent.t==1.0);
  // Exercise the planar diagonal case under the actual HM scope as well.
  tangent.t=42;
  assert(!lsr::intersect({{-1,-1,2*radius},{1,1,0}},tiny,0,2,tangent)&&tangent.t==42);
  assert(lsr::intersect({{-1,-1,radius},{1,1,0}},tiny,0,2,tangent)&&tangent.t==1.0);
 }

 // Exercise the actual active HM scope with both signs, all axes,
 // independent direction signs and neighbours of the grazing limit.
 std::size_t checked06=0;
 for(int p=510;p<=1000;p+=10)for(int j=1060;j<=1074;++j){
  const double d=std::ldexp(1.,p),eps=std::ldexp(1.,-j),r=d*eps;
  for(int i=0;i<3;++i)for(int mask=0;mask<8;++mask){
   double v[3]={mask&1?-1.:1.,mask&2?-1.:1.,mask&4?-1.:1.};
   double o[3]={-v[0]*d,-v[1]*d,-v[2]*d};o[i]=0;v[i]*=eps;
   const lsr::Ray ray{{o[0],o[1],o[2]},{v[0],v[1],v[2]}};
   for(double radius:{r/4,r/2,std::nextafter(r,0.),r,std::nextafter(r,2.),r*2,r*4}){
    tangent.t=42;
    bool found=lsr::intersect(ray,{{},radius,{}},0,2*d,tangent);
    assert(found==(radius>=r));
    assert(tangent.t==(found?d:42));
    if(found)assert(std::abs(lsr::dot(tangent.normal,tangent.normal)-1)<1e-14);
    ++checked06;
   }
   assert(!lsr::intersect(ray,{{},r*2,{}},0,d/2,tangent));
  }
 }
 std::cout<<"PASS active HM mixed-scale classifications "<<checked06<<"\n";
 std::size_t checked28=0;
 for(int e=510;e<=1000;e+=10)for(int re=-1000;re<=-550;re+=25){
  const double d=std::ldexp(1.,e),radius=std::ldexp(1.,re);
  for(int axis=0;axis<3;++axis)for(double sign:{-1.,1.})
   for(double offset:{-2.,-1.,-0.5,0.,0.5,1.,2.}){
    const int j=(axis+1)%3,k=(axis+2)%3;
    double o[3]{},v[3]{};o[axis]=-sign*d;o[j]=offset*radius;v[axis]=sign;
    tangent.t=42;
    const bool found=lsr::intersect({{o[0],o[1],o[2]},{v[0],v[1],v[2]}},{{},radius,{}},0,2*d,tangent);
    assert(found==(std::abs(offset)<=1.) && tangent.t==(found?d:42));
    if(found){
     const double n[]{tangent.normal.x,tangent.normal.y,tangent.normal.z};
     assert(std::abs(n[axis]+sign*std::sqrt(1-offset*offset))<1e-14 && std::abs(n[j]-offset)<1e-14 && std::abs(n[k])<1e-14);
    }
    ++checked28;
   }
 }
 std::cout<<"PASS active HM far axial classifications and normals "<<checked28<<"\n";


 for(int speed_exp:{-4,0,4,64,256})for(int sense:{-1,1}){
  double speed=std::ldexp(1.,speed_exp),d=std::ldexp(1.,710),eps=std::ldexp(1.,-1060);
  double t=sense*d/speed,r=std::abs(t)*eps;
  lsr::Ray probe{{-sense*d,sense*d,0},{speed,-speed,eps}};
  assert(!lsr::intersect(probe,{{},r/2,{}},-2*std::abs(t),2*std::abs(t),tangent));
  assert(lsr::intersect(probe,{{},r*2,{}},-2*std::abs(t),2*std::abs(t),tangent));
  assert(tangent.t==t&&std::abs(tangent.normal.z-0.5*sense)<1e-14);
  assert(tangent.normal.x<0 && tangent.normal.y>0);
 }
 Scene scene;
 scene.spheres.push_back({{0,0,0},1,0});
 Hit hit;
 assert(!scene.intersect({{2,0,1e9f},{0,0,-1}},hit));
 assert(scene.intersect({{0,0,1e9f},{0,0,-1}},hit)&&hit.n.z==1);
 for(double scale:{1e-5,1e-3,1.,1e6}){
  lsr::Rng rng(7);
  lsr::Sphere light{{0,0,-3*scale},scale,{{0,0,0},{4,2,1}}};
  auto v=lsr::trace({{0,0,0},{0,0,-1}},{light},rng,1,{},scale);
  assert(v.x==4&&v.y==2&&v.z==1);
 }
 constexpr double u=1./4096;
 const WorldPoint origin{1e9,-1e9,1e9};
 const auto file=(std::filesystem::path(__FILE__).parent_path()/"offset_fixture.obj").string();
 const Mesh distant=loadObjRelative(file,origin);
 const Mesh local{{{0,0,0},{float(u),0,0},{0,float(u),0}},{{0,1,2}}};
 assert(distant.v.size()==3 && distant.v[1].x==u && distant.v[2].y==u);
 assert(loadObj(file).v[1].x==float(origin.x));
 assert(relativePosition({-1e9-u,0,0},{-1e9,0,0}).x==-u);
 auto rejects=[](auto f){try{f();return false;}catch(const std::runtime_error&){return true;}};
 assert(rejects([]{relativePosition({1e100,0,0},{});}));
 assert(rejects([]{relativePosition({NAN,0,0},{});}));
 using namespace inference;
 Image rgb(1,1); rgb.px={0,128,255};
 std::array<float,3> input{};
 prepareRGB(rgb,input,unitRGB);
 assert(input[0]==0 && std::abs(input[1]-128./255)<1e-7 && input[2]==1);
 prepareRGB(rgb,input,signedRGB);
 assert(input[0]==-1 && input[2]==1 && std::abs(input[1]-1./255)<1e-7);
 prepareRGB(rgb,input,{1,{0,120,250},{1,2,5}});
 assert(input[1]==4 && input[2]==1 && rgb.px[1]==128);
 assert(rejects([&]{prepareRGB(rgb,input,{1,{},{1,0,1}});}));
 assert(rejects([&]{prepareRGB(rgb,{},unitRGB);}));
 std::cerr<<"FP64 origin, local FP32 and RGB contracts PASS\n";
 for(bool path:{false,true}){
  RenderOptions o;
  o.width=32;o.height=18;o.path=path;o.spp=32;o.denoise=false;
  auto preview=render(&local,o);
  assert(preview.px==render(&distant,o).px);
  Mesh reversed=local;
  reversed.v[1].x=0;
  assert(preview.px!=render(&reversed,o).px);
  Mesh triangle{{{-1,0,0},{1,0,0},{0,2,0}},{{0,1,2}}};
  WorldView nearView,farView;
  nearView.target={0,1,0};
  farView.anchor=origin;
  farView.target={origin.x,origin.y+1,origin.z};
  for(double x:{-.25,0.,.125,2.25}){
   assert(nearView.frame.advance({x,1,4}));
   assert(farView.frame.advance({origin.x+x,origin.y+1,origin.z+4}));
   o.view=&nearView;
   auto reference=render(&triangle,o);
   o.view=&farView;
   assert(render(&triangle,o).px==reference.px);
  }
  o.view=nullptr;
  auto a=render(nullptr,o);
  assert(a.px==render(nullptr,o).px);
  assert(*std::max_element(a.px.begin(),a.px.end())>*std::min_element(a.px.begin(),a.px.end()));
  std::cerr<<(path?"Path":"Ray")<<" deterministic RGB PASS\n";
 }
}
