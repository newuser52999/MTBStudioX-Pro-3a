// Private Windows desktop integration. Only file paths cross the process boundary
// unless the operator explicitly selects the local prompt menu.
#pragma once
#include "studio_config.hpp"
#include <shellapi.h>
#include <utility>
namespace studio {
inline constexpr unsigned menu=48101,prompt=48102;
inline std::filesystem::path pending;
inline bool startup(){
 int count=0;
 auto argv=CommandLineToArgvW(GetCommandLineW(),&count);
 if(!argv)return false;
 if(count==3 && std::wstring_view(argv[1])==L"--studio-open")pending=argv[2];
 LocalFree(argv);
 return !pending.empty();
}
inline auto consume(){return std::exchange(pending,std::filesystem::path{});}
inline void install(HWND window){
 auto bar=GetMenu(window);
 if(!bar){bar=CreateMenu();if(!bar||!SetMenu(window,bar))return;}
 AppendMenuW(bar,MF_STRING,menu,L"Re&Create / ReEdit");
 AppendMenuW(bar,MF_STRING,prompt,L"Use AI &prompt in Studio");
 DrawMenuBar(window);
}
inline void show(HWND window,const std::filesystem::path& file,const std::string& text){
 wchar_t image[32768]{};
 auto len=GetModuleFileNameW(nullptr,image,32768);
 if(!len||len>=32768)return;
 std::wstring cmd=L"\"" STUDIO_PYTHON L"\" -I -B \"" STUDIO_UI L"\" \"" STUDIO_BUILD L"\" --host \"";
 cmd+=image;
 cmd+=L"\" --config \"";
 cmd+=std::filesystem::path(image).parent_path().filename().wstring()+L"\"";
 if(!file.empty())cmd+=L" --source \""+file.wstring()+L"\"";
 if(!text.empty()){
   if(text.size()>512||text.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ,.-_")!=std::string::npos){
     MessageBoxW(window,L"Use a short generator brief with plain words.",L"Studio",MB_OK);return;
   }
   cmd+=L" --prompt=\""+std::wstring(text.begin(),text.end())+L"\"";
 }
 STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION process{};
 if(cmd.size()>=32767||!CreateProcessW(STUDIO_PYTHON,cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,STUDIO_BUILD,&si,&process)){
   MessageBoxW(window,L"Could not launch the Studio tools. Check the private build directory.",L"Studio",MB_OK|MB_ICONERROR);return;
 }
 CloseHandle(process.hThread);CloseHandle(process.hProcess);
}
}
