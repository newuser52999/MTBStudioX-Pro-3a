#include "clone_export.hpp"
#include "clone_prompt.hpp"
#include <cassert>
int main(int argc,char** argv){
 using namespace mtb::clone::exporting;
 assert(argc==2); fs::path root=argv[1];
 auto a=root/"staged", b=root/"out.mtb";
 {std::ofstream f(a); f<<"generated project";}
 assert(publish(a,b)==Status::verified);
 assert(fs::exists(a));
 assert(equal_files(a,b));
 assert(publish(a,b)==Status::destination_exists);
 assert(publish(a,root/"bad.txt")==Status::invalid_path);
 assert(publish(root/"missing",root/"missing.mtb")==Status::invalid_path);
 {std::ofstream f(b); f<<"different";}
 assert(!equal_files(a,b));
 assert(publish(a,b)==Status::destination_exists);
 assert(!equal_files(a,root/"missing"));
}
