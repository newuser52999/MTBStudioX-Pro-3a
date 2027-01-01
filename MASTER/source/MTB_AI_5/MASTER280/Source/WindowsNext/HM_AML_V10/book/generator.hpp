#pragma once
#include <string_view>
#include <utility>
#include "reference.hpp"
#include <array>
namespace mtb::math10::book {
// Same order as prompt::domain_names. Only fixed local questions reach the index.
inline std::string guidance(unsigned domain,const std::filesystem::path& root){
 static constexpr std::array<const char*,8> topics{{
 "Chebyshev approximation Clenshaw","quaternion SLERP rotation",
 "Poisson multigrid","Fourier FFT spectral wavelet",
 "differential geometry curvature","Lie groups quaternion SLERP IK",
 "symplectic Verlet integration","discrete cosine transform DCT"}};
 if(domain>=topics.size())return {};
 auto answer=query(std::string("/math ask ")+topics[domain],root);
 if(!answer)return {};
 auto i=answer->find("1. /math ");
 if(i==std::string::npos)return "\nMath recall unavailable.";
 i+=3;
 return "\nMTB maths reference: "+answer->substr(i,answer->find('\n',i)-i);
}
}

namespace mtb::math10::book {
inline std::string export_guidance(const std::string& cmd,const std::filesystem::path& profile){
 if(cmd=="/mtb-creative export" || cmd.rfind("/mtb-generators export",0)==0){
  std::string summary;
  for(unsigned i=0;i<5;++i)summary+=guidance(i,profile);
  return summary;
 }
 if(cmd.rfind("/mtb-creative character-",0)==0)return guidance(5,profile);
 constexpr std::string_view prefix="/mtb-creative generate ";
 if(cmd.rfind(prefix,0)!=0)return {};
 const auto name=cmd.substr(prefix.size(),cmd.find(' ',prefix.size())-prefix.size());
 static constexpr std::pair<std::string_view,unsigned> map[]={
  {"text3d",4},{"stage",2},{"asset",4},{"video",1},{"movie",6},{"music",7}};
 for(const auto& item:map)if(name==item.first)return guidance(item.second,profile);
 return {};
}
}
