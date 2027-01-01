#pragma once
#include "unified_scene_runtime.hpp"
#include <sstream>
#include <iomanip>
#include <locale>
namespace mtbx::core {
struct RuntimeConfig { PhysicsSettings settings{}; SceneSolver solver=SceneSolver::automatic; };
inline std::string encode_config(const RuntimeConfig& c){
 validate_settings(c.settings); int mode=static_cast<int>(c.solver); if(mode<0||mode>2)throw std::invalid_argument("solver");
 const auto& s=c.settings; std::ostringstream o; o.imbue(std::locale::classic()); o<<std::setprecision(17)<<"MTBX-CONFIG 1 "<<mode<<' '<<s.gravity.x<<' '<<s.gravity.y<<' '<<s.gravity.z<<' '<<s.timestep<<' '<<s.restitution<<' '<<s.iterations<<' '<<s.workers<<' '<<s.automatic_workers; return o.str();
}
inline RuntimeConfig decode_config(const std::string& data){
 if(data.size()>4096)throw std::invalid_argument("config size");
 std::istringstream i(data); i.imbue(std::locale::classic()); std::string magic,extra; int version,mode,automatic; RuntimeConfig c; auto& s=c.settings;
 if(!(i>>magic>>version>>mode>>s.gravity.x>>s.gravity.y>>s.gravity.z>>s.timestep>>s.restitution>>s.iterations>>s.workers>>automatic)||magic!="MTBX-CONFIG"||version!=1||mode<0||mode>2||(automatic!=0&&automatic!=1)||(i>>extra))throw std::invalid_argument("config format");
 s.automatic_workers=automatic!=0; c.solver=static_cast<SceneSolver>(mode); validate_settings(s); return c;
}
}
