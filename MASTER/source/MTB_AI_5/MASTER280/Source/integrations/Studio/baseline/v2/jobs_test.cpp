#include "clone_jobs.hpp"
#include <cassert>
using namespace mtb::clone;
int main(int argc,char** argv){assert(argc==2); fs::path p=fs::path(argv[1])/"jobs.snapshot"; JobQueue q;
 assert(q.enqueue({"a model.obj",1,{}})); assert(!q.enqueue({"a model.obj",1,{}})); assert(!q.enqueue({"../bad",1,{}}));
 assert(!q.transition("a model.obj",JobState::complete)); assert(q.transition("a model.obj",JobState::running));
 assert(q.save(p)); assert(!q.save(p)); JobQueue recovered; assert(recovered.load(p)); assert(recovered.jobs().at("a model.obj").state==JobState::paused);
 assert(recovered.transition("a model.obj",JobState::queued)); assert(recovered.transition("a model.obj",JobState::running)); assert(recovered.transition("a model.obj",JobState::complete));
 auto bad=p; bad+=".bad"; {std::ofstream f(bad);f<<"MTB-JOBS-1\n2\n0 \"ok\"\n";} assert(!recovered.load(bad)); assert(recovered.jobs().size()==1); }
