// Entry point fixture. A normal invocation must preserve its return value.
#ifdef _WIN32
#include <windows.h>
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){return 23;}
#else
int main(int,char**){return 23;}
#endif
