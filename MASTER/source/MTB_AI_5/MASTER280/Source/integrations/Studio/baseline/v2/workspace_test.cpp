#include "clone_workspace.hpp"
#include "clone_pipeline.hpp"
#include "clone_prompt.hpp"
#include "clone_export.hpp"
#include "clone_dependencies.hpp"
#include <cassert>
#include <fstream>
int main(int argc,char** argv) {
 using namespace mtb::clone;
 assert(argc==2);
 auto w=default_workspace(argv[1]);
 assert(validate_workspace(w)==WorkspaceError::none);
 assert(validate_workspace(default_workspace({}))==WorkspaceError::empty_path);
 auto bad=w; bad.output=w.input; assert(validate_workspace(bad)==WorkspaceError::overlap);
 bad=w; bad.output=w.input/"nested"; assert(validate_workspace(bad)==WorkspaceError::overlap);
 bad=w; bad.processing=w.output/"nested"; assert(validate_workspace(bad)==WorkspaceError::overlap);
 fs::create_directories(w.input);
 std::ofstream(w.input/"model.obj")<<"test";
 bad=w; bad.output=w.input/"model.obj"; assert(validate_workspace(bad)==WorkspaceError::not_directory);
 auto p=preview_workspace(w); assert(p.error==WorkspaceError::none); assert(!p.scan.error); assert(p.scan.entries.size()==1); assert(p.scan.entries[0].kind==AssetKind::model);
 assert(!fs::exists(w.output)); assert(fs::exists(w.input/"model.obj"));
}
