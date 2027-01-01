#pragma once
#include "backend.hpp"
#include <sstream>
#include <iomanip>
#include <locale>
namespace mtbx::core {
inline void validate_settings(const BackendSettings& s){
 if((s.backend!=Backend::V1 && s.backend!=Backend::V2Pro && s.backend!=Backend::V3Evolution)|| !std::isfinite(s.restitution)||s.restitution<0||s.restitution>1||!std::isfinite(s.friction)||s.friction<0||!s.iterations||!s.budget) throw std::invalid_argument("settings");
}
inline std::string encode_settings(const BackendSettings& s){validate_settings(s);std::ostringstream out;out.imbue(std::locale::classic());out<<"MTBX1 "<<static_cast<int>(s.backend)<<' '<<std::setprecision(17)<<s.restitution<<' '<<s.friction<<' '<<s.iterations<<' '<<s.budget;return out.str();}
inline BackendSettings decode_settings(const std::string& text){std::istringstream in(text);in.imbue(std::locale::classic());std::string tag,extra;int mode;long long iterations,budget;BackendSettings s;if(!(in>>tag>>mode>>s.restitution>>s.friction>>iterations>>budget)||tag!="MTBX1"||mode<0||mode>2||iterations<1||budget<1||iterations>1000000||budget>1000000||(in>>extra))throw std::invalid_argument("configuration");s.backend=static_cast<Backend>(mode);s.iterations=static_cast<unsigned>(iterations);s.budget=static_cast<unsigned>(budget);validate_settings(s);return s;}
class Runtime {
 BackendSettings settings_{};
 public:
 const BackendSettings& settings() const noexcept{return settings_;}
 void configure(const BackendSettings& s){validate_settings(s);if(s.iterations>1000000||s.budget>1000000)throw std::invalid_argument("limits");settings_=s;}
 void load(const std::string& text){configure(decode_settings(text));}
 std::string save() const{return encode_settings(settings_);}
 void step(std::vector<RotatingSphere>& b,ContactCache& c,Vec g,double dt) const {step_backend(b,c,g,dt,settings_);}
};
}
