#include "intelligence/mtb_character_surface.hpp"
#include <iostream>
#include <fstream>
#include <limits>
#include <random>
namespace C=mtb::ai::creative;
namespace V=C::character_v1;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 int errors=0,tests=0;
 auto check=[&](bool ok,const char* s){++tests;if(!ok){if(++errors<=12)std::cout<<"FAIL "<<s<<"\n";}};
 const double inf=std::numeric_limits<double>::infinity();
 auto ray=[](double x,double y,double r){return C::hit_sphere({x,y,0},{1,0,0},C::Sphere{{0,0,0},r,{}});};
 using V::surface_detail::smooth_min;
 check(ray(-1e12,3,5)==1e12-4,"far ray");
 check(ray(-1e12,5,5)==1e12,"tangent");
 check(ray(-1e12,std::nextafter(5.,6.),5)==inf,"near miss");
 check(ray(0,0,3)==3,"inside");
 check(std::abs(ray(-3e200,0,1e200)/1e200-2)<1e-13,"huge radius");
 check(ray(-3e200,2e200,1e200)==inf,"huge miss");
 check(ray(-2,0,-1)==inf,"invalid radius");
 check(ray(-2,NAN,1)==inf,"NaN");
 check(smooth_min(-1e308,1e308,1)==-1e308,"left");
 check(smooth_min(1e308,-1e308,1)==-1e308,"right");
 check(smooth_min(1,2,2)==.875,"blend");
 check(smooth_min(1,2,0)==1,"hard union");
 std::mt19937_64 rng(24);
 for(int i=0;i<4096;++i){
  auto u=[&](){return double(rng()>>11)*0x1p-53;};
  double r=std::ldexp(1+u(),int(rng()%1024)-4),y=r*1.2*u(),x=-3*r;
  double t=ray(x,y,r),h=y/r;
  check(y>r?t==inf:std::abs(t/r-(3-std::sqrt((1-h)*(1+h))))<1e-12,"sphere stress");
  double k=std::ldexp(1+u(),int(rng()%2021)-1000),a=k*(2*u()-1),b=k*(2*u()-1);
  double w=(std::max)(0.,1-std::abs(a/k-b/k));
  check(std::abs(smooth_min(a,b,k)/k-((std::min)(a/k,b/k)-w*w*.25))<1e-13,"blend stress");
 }
 std::ofstream out(argv[1],std::ios::binary);
 auto dump=[&](const auto& v){for(auto& x:v)out.write(reinterpret_cast<const char*>(&x),sizeof(x));};
 auto movie=C::cinematic(C::creative_weights,64,48,4,30,.5,.5);
 check(movie.ok,"movie");dump(movie.rgb);dump(movie.depth);dump(movie.object);
 auto model=V::generate({.5,.5,.5},24,32,C::Mode::Native);
 auto body=V::build_surface(model,40);
 check(body.ok && body.geometry.vertices.size()>0,"character");dump(body.geometry.vertices);dump(body.geometry.indices);dump(body.geometry.normals);
 out.close();if(!out)return 3;
 std::cout<<"frames "<<movie.frames<<" vertices "<<body.geometry.vertices.size()<<" tests "<<tests<<" failures "<<errors<<"\n";
 return errors?1:0;
}
