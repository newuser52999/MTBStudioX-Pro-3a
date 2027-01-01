#pragma once
#include "tuning.hpp"
#include <sstream>
#include <iomanip>
#include <locale>
namespace mtbx::core {
inline std::string encode_calibration(const std::vector<WorkerSample>& samples){
 if(samples.size()>64)throw std::invalid_argument("profile size");
 (void)choose_workers(samples); std::ostringstream out;out.imbue(std::locale::classic());out<<"MTBX-CAL 1 "<<samples.size()<<'\n'<<std::setprecision(17);
 for(auto s:samples){out<<s.workers<<' '<<s.milliseconds<<'\n';}return out.str();
}
inline std::vector<WorkerSample> decode_calibration(const std::string& data){
 if(data.size()>8192)throw std::invalid_argument("profile size");
 std::istringstream in(data);in.imbue(std::locale::classic());std::string magic;unsigned version,n;
 if(!(in>>magic>>version>>n)||magic!="MTBX-CAL"||version!=1||n>64)throw std::invalid_argument("profile header");
 std::vector<WorkerSample> samples;for(unsigned i=0;i<n;++i){WorkerSample s{};if(!(in>>s.workers>>s.milliseconds))throw std::invalid_argument("profile sample");samples.push_back(s);}
 std::string extra;if(in>>extra)throw std::invalid_argument("profile trailing data");(void)choose_workers(samples);return samples;
}
}
