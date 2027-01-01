#include "clone_queue.hpp"
#include <cassert>
#include <fstream>
using namespace mtb::clone;
int main(int argc,char** argv){
 assert(argc==2); auto w=default_workspace(argv[1]); fs::create_directories(w.input);
 std::ofstream(w.input/"a.obj")<<"a"; std::ofstream(w.input/"unknown.xyz")<<"x";
 FolderQueue q(w); auto t=std::chrono::steady_clock::now(); using namespace std::chrono_literals;
 assert(q.poll(false,t).ready.empty());
 assert(q.poll(true,t).ready.empty());
 assert(q.poll(true,t+1s).ready.empty());
 assert(q.poll(true,t+2s).ready.size()==1);
 assert(q.poll(true,t+3s).ready.empty());
 std::ofstream(w.input/"a.obj",std::ios::app)<<"b";
 assert(q.poll(true,t+4s).ready.empty());
 assert(q.poll(true,t+6s).ready.size()==1);
 assert(q.poll(true,t+7s,2s,1).truncated);
 assert(q.poll(true,t+8s).ready.empty());
 assert(q.poll(true,t+10s).ready.size()==1);
 fs::remove(w.input/"a.obj"); assert(q.poll(true,t+11s).ready.empty());
 assert(fs::exists(w.input/"unknown.xyz"));
}
