#pragma once
#include "runtime_settings.hpp"
namespace mtbx::core {
struct MemoryDiagnostics { std::size_t body_bytes{}, bounds_bytes{}, order_bytes{}, pair_bytes{}, contacts{}, staging_bytes{}; };
inline MemoryDiagnostics memory_diagnostics(const std::vector<ExpandedBody>& b,const ContactCache& c,const ExpandedWorkspace& w) noexcept {
 return {b.capacity()*sizeof(ExpandedBody),w.bounds.capacity()*sizeof(ExpandedBounds),w.order.capacity()*sizeof(std::size_t),w.pairs.capacity()*sizeof(std::pair<std::size_t,std::size_t>),c.size(),w.staging.capacity()*sizeof(ExpandedBody)};
}
inline MemoryDiagnostics step_monitored(const RuntimeSettings& settings,std::vector<ExpandedBody>& b,ContactCache& c,ExpandedWorkspace& w,ExpandedDiagnostics* d=nullptr){settings.step(b,c,w,d);return memory_diagnostics(b,c,w);}
}
