#pragma once
#include "tuning.hpp"
#include <sstream>
#include <iomanip>
#include <locale>
namespace mtbx::core {
inline std::string diagnostics_csv(const ExpandedDiagnostics& d){
 if(!std::isfinite(d.elapsed_ms)||d.elapsed_ms<0||d.workers<1||d.workers>64||d.iterations<1)throw std::invalid_argument("invalid diagnostics");
 std::ostringstream out;out.imbue(std::locale::classic());
 out<<"bodies,candidates,resolved,active_contacts,iterations,workers,elapsed_ms\n"<<d.bodies<<','<<d.candidates<<','<<d.resolved<<','<<d.active_contacts<<','<<d.iterations<<','<<d.workers<<','<<std::setprecision(std::numeric_limits<double>::max_digits10)<<d.elapsed_ms<<'\n';return out.str();
}
}
