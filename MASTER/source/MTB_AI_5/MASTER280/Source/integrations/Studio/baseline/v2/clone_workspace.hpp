#pragma once
#include "clone_request.hpp"
#include "clone_importer.hpp"
#include <array>
namespace mtb::clone {
struct Workspace { fs::path input, processing, output, verification; };
inline Workspace default_workspace(const fs::path& root) {
 if(root.empty()) return {};
 return {root/"01_Source_Input",root/"02_Processing",root/"03_New_Clone_Output",root/"04_Verification"};
}
enum class WorkspaceError { none, empty_path, filesystem_error, overlap, not_directory };
inline bool prefix_path(const fs::path& a,const fs::path& b) {
 auto j=b.begin();
 for(auto i=a.begin();i!=a.end();++i,++j) if(j==b.end()||*i!=*j) return false;
 return true;
}
inline WorkspaceError validate_workspace(const Workspace& w) {
 std::array paths{w.input,w.processing,w.output,w.verification};
 for(auto& p:paths) {
  if(p.empty()) return WorkspaceError::empty_path;
  std::error_code ec;
  auto absolute=fs::absolute(p,ec);
  if(ec) return WorkspaceError::filesystem_error;
  p=fs::weakly_canonical(absolute,ec);
  if(ec||p.empty()) return WorkspaceError::filesystem_error;
  const bool exists=fs::exists(p,ec);
  if(ec) return WorkspaceError::filesystem_error;
  if(exists && !fs::is_directory(p,ec)) return WorkspaceError::not_directory;
  if(ec) return WorkspaceError::filesystem_error;
 }
 for(std::size_t i=0;i<paths.size();++i) for(std::size_t j=i+1;j<paths.size();++j)
  if(prefix_path(paths[i],paths[j])||prefix_path(paths[j],paths[i])) return WorkspaceError::overlap;
 return WorkspaceError::none;
}
struct WorkspacePreview { WorkspaceError error; ImportScan scan; };
inline WorkspacePreview preview_workspace(const Workspace& w,std::size_t limit=10000) {
 auto error=validate_workspace(w);
 if(error!=WorkspaceError::none) return {error,{}};
 return {error,scan_directory(w.input,limit)};
}
}
