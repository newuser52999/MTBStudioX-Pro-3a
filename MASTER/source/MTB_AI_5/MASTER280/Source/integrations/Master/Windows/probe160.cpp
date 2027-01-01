// Independent Win32 menu smoke check. No project or profile is opened.
#include "native160.hpp"
extern "C" void menu_probe_entry(){
 bool ok=mtb160::menu_test();
 for(unsigned i=mtb160::first;i<=mtb160::copy_id;++i)
  ok=ok && mtb160::decode(i).route!=nullptr;
 ExitProcess(ok?0:1);
}
