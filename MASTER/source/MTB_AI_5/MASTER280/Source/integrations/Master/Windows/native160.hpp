// Win32 owns all handles on the UI thread. Native jobs have a fresh output root.
#pragma once
#include <windows.h>
#include <commdlg.h>
#include "routes160.hpp"
namespace mtb160 {
inline HMENU make_menu(){
 HMENU root=CreatePopupMenu();
 if(!root)return nullptr;
 for(unsigned m=0;m<3;++m){
  auto sub=CreatePopupMenu();
  if(!sub){DestroyMenu(root);return nullptr;}
  for(unsigned r=0;r<9;++r){
   if(!AppendMenuW(sub,MF_STRING,first+9*m+r,labels[r])){
    DestroyMenu(sub);DestroyMenu(root);return nullptr;
   }
  }
  if(!AppendMenuW(root,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),captions[m])){
   DestroyMenu(sub);DestroyMenu(root);return nullptr;
  }
 }
 if(!AppendMenuW(root,MF_SEPARATOR,0,nullptr)||
    !AppendMenuW(root,MF_STRING,copy_id,L"Save As portable V9 copy...")||
    !AppendMenuW(root,MF_STRING,review_id,L"Preview saved engine outputs...")){
  DestroyMenu(root);return nullptr;
 }
 auto assets=CreatePopupMenu();
 if(!assets){DestroyMenu(root);return nullptr;}
 for(unsigned i=0;i<8;++i){
  if(!AppendMenuW(assets,MF_STRING,asset_id+i,labels[i])){
   DestroyMenu(assets);DestroyMenu(root);return nullptr;
  }
 }
 if(!AppendMenuW(root,MF_SEPARATOR,0,nullptr)||
    !AppendMenuW(root,MF_STRING,pack_id,L"Export editable V9 ZIP...")||
    !AppendMenuW(root,MF_STRING,restore_id,L"Reopen editable ZIP as a copy...")||
    !AppendMenuW(root,MF_POPUP,reinterpret_cast<UINT_PTR>(assets),L"Export engine assets")){
   DestroyMenu(assets);DestroyMenu(root);return nullptr;
 }
 return root;
}
inline bool menu_test(){
 auto menu=make_menu();
 if(!menu)return false;
 bool ok=GetMenuItemCount(menu)==10 && GetMenuItemID(menu,5)==review_id && GetMenuItemID(menu,4)==copy_id;
 for(int m=0;m<3;++m){
  auto sub=GetSubMenu(menu,m);
  ok=ok&&GetMenuItemCount(sub)==9;
  for(int r=0;r<9;++r){
   wchar_t text[64];
   ok=ok&&GetMenuItemID(sub,r)==first+9*m+r &&
    GetMenuStringW(sub,r,text,64,MF_BYPOSITION)>0 && !lstrcmpW(text,labels[r]);
  }
 }
 DestroyMenu(menu);
 return ok;
}
inline bool attach_menu(HWND w){
 auto top=GetMenu(w);
 auto menu=make_menu();
 if(!menu)return false;
 if(!top||!AppendMenuW(top,MF_POPUP,reinterpret_cast<UINT_PTR>(menu),L"&Generators")){
  DestroyMenu(menu);return false;
 }
 DrawMenuBar(w);return true;
}
inline constexpr UINT_PTR timer160=48290;
struct Job{
 HANDLE child;
 bool archive;
 wchar_t source[32768];
 wchar_t folder[32768];
 wchar_t image[32768];
 wchar_t line[32768];
};
inline Job* active=nullptr;
inline void dispose(Job* j){
 if(j->child)CloseHandle(j->child);
 HeapFree(GetProcessHeap(),0,j);
}
// Only absolute regular Windows file names are passed. No shell, trailing
// separator, user-provided switches or ambiguous embedded quotes.
inline bool add(wchar_t* line,const wchar_t* s){
 auto n=lstrlenW(s);
 if(!n||s[n-1]==L'\\'||lstrlenW(line)+n+4>=32767)return false;
 for(int i=0;i<n;++i)if(s[i]==L'"'||s[i]<32)return false;
 if(*line)lstrcatW(line,L" ");
 lstrcatW(line,L"\"");lstrcatW(line,s);lstrcatW(line,L"\"");return true;
}
inline bool choose(HWND w,unsigned id,const wchar_t* src){
 if(active||(!valid(id)&&!package_menu(id))||lstrlenW(src)>=32768)return false;
 if((id==copy_id||(package_menu(id)&&id!=restore_id))&&!*src){MessageBoxW(w,L"Open a saved project first.",L"Save As",MB_ICONINFORMATION);return true;}
 auto j=static_cast<Job*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(Job)));
 if(!j)return false;
 active=j;
 j->archive=package_menu(id)&&id!=restore_id;
 if(id==restore_id){
  OPENFILENAMEW from{};
  from.lStructSize=sizeof(from);from.hwndOwner=w;from.lpstrFile=j->source;from.nMaxFile=32768;
  from.lpstrFilter=L"Editable V9 ZIP\0*.zip\0";
  from.lpstrTitle=L"Choose a trusted editable V9 ZIP";
  from.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT;
  if(!GetOpenFileNameW(&from)){bool cancel=!CommDlgExtendedError();active=nullptr;dispose(j);return cancel;}
 }else lstrcpyW(j->source,src);
 src=j->source;
 OPENFILENAMEW d{};
 d.lStructSize=sizeof(d);d.hwndOwner=w;d.nMaxFile=32750;d.lpstrFile=j->folder;
 d.lpstrTitle=*src?L"Name a NEW folder for a copy of the last saved project":L"Name a NEW folder for the generated project";
 d.Flags=OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT|OFN_NOREADONLYRETURN;
 if(j->archive){
  d.lpstrTitle=L"Choose an unused ZIP name for the saved project";
  d.lpstrFilter=L"Verified package\0*.zip\0";d.lpstrDefExt=L"zip";
 }else if(id==restore_id)d.lpstrTitle=L"Name a NEW folder for the reopened copy";
 if(!GetSaveFileNameW(&d)){bool cancel=!CommDlgExtendedError();active=nullptr;dispose(j);return cancel;}
 wchar_t token[6]{};
 for(int i=4;i>=0;--i){token[i]=static_cast<wchar_t>(L'0'+id%10);id/=10;}
 auto n=GetModuleFileNameW(nullptr,j->image,32768);
 bool ready=n&&n<32768 && add(j->line,j->image)&&add(j->line,L"--master160")&&add(j->line,token)&&
    add(j->line,j->folder)&&(!*src||add(j->line,src));
 STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
 if(ready&&SetTimer(w,timer160,150,nullptr)){
  if(CreateProcessW(j->image,j->line,nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)){
   CloseHandle(pi.hThread);j->child=pi.hProcess;return true;
  }
  KillTimer(w,timer160);
 }
 active=nullptr;dispose(j);return false;
}
inline void preview_saved(HWND w,const wchar_t* file){
 if(!*file){MessageBoxW(w,L"Open a saved project first.",L"Preview",MB_ICONINFORMATION);return;}
 auto j=static_cast<Job*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(Job)));
 bool ok=false;
 if(j){
  auto n=GetModuleFileNameW(nullptr,j->image,32768);
  STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
  if(n&&n<32768&&add(j->line,j->image)&&add(j->line,L"--master160")&&
     add(j->line,L"48300")&&add(j->line,file)&&
     CreateProcessW(j->image,j->line,nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)){
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);ok=true;
  }
  dispose(j);
 }
 if(!ok)MessageBoxW(w,L"Could not start the preview.",L"Generators",MB_ICONERROR);
}
template<typename Open> inline bool handle(HWND w,HWND status,UINT msg,WPARAM a,LPARAM b,const wchar_t* file,bool busy,Open open){
 if(msg==WM_COMMAND&&!b&&!HIWORD(a)&&LOWORD(a)==review_id){preview_saved(w,file);return true;}
 if(msg==WM_COMMAND&&!b&&!HIWORD(a)&&(valid(LOWORD(a))||package_menu(LOWORD(a)))){
  if(active||busy){MessageBoxW(w,L"Wait for the current job to finish.",L"Generators",MB_ICONINFORMATION);return true;}
  if(!choose(w,LOWORD(a),file))MessageBoxW(w,L"Could not start the private project job.",L"Generators",MB_ICONERROR);
  else if(active&&status)SetWindowTextW(status,active->archive?L"Exporting and checking the saved V9 project...":L"Building a private V9 copy. Only saved changes are included.");
  return true;
 }
 if(msg==WM_CLOSE&&active){
  MessageBoxW(w,L"Wait for the project job before closing.",L"Generators",MB_ICONINFORMATION);return true;
 }
 if(msg==WM_TIMER&&a==timer160){
  auto j=active;
  if(!j||!j->child||busy||WaitForSingleObject(j->child,0)==WAIT_TIMEOUT)return true;
  KillTimer(w,timer160);
  active=nullptr;
  DWORD code=1;
  bool ok=GetExitCodeProcess(j->child,&code)&&code==0;
  if(j->archive){
   DWORD attrs=GetFileAttributesW(j->folder);
   ok=ok&&attrs!=INVALID_FILE_ATTRIBUTES&&!(attrs&FILE_ATTRIBUTE_DIRECTORY);
   if(status)SetWindowTextW(status,ok?L"Verified ZIP ready.":L"Export failed.");
   if(!ok)MessageBoxW(w,L"Export failed. Check the selected engine, saved project and unused ZIP name.",L"Generators",MB_ICONERROR);
   dispose(j);return true;
  }
  lstrcatW(j->folder,L"\\Project.mtbx");
  ok=ok&&GetFileAttributesW(j->folder)!=INVALID_FILE_ATTRIBUTES;
  if(status)SetWindowTextW(status,ok?L"Verified V9 copy ready.":L"Project job failed. Check the saved project and use an unused folder.");
  bool load=ok && MessageBoxW(w,L"Open the verified copy now? Unsaved changes in this window will be discarded.",L"Generators",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES;
  if(!ok)MessageBoxW(w,L"Could not verify a new copy. Check the saved source, worker and destination.",L"Generators",MB_ICONERROR);
  if(load){try{open(j->folder);}catch(...){dispose(j);throw;}}
  dispose(j);return true;
 }
 if(msg==WM_DESTROY&&active&&active->child){KillTimer(w,timer160);dispose(active);active=nullptr;}
 return false;
}
}
