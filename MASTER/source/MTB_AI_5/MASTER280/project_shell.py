"""Generate a Windows-only target in the binary directory from pinned sources."""

import json, sys, hashlib
from pathlib import Path

base = Path(__file__).resolve().parent
sys.path.insert(0, str(base))
from desktop120 import stage

host = base / "Source/WindowsNext/Source/AppShell"


def project(out, python, build, host=host):
    out = Path(out).resolve()
    if out.is_relative_to(base):
        raise ValueError("Use an out-of-tree build")
    out.mkdir(parents=True, exist_ok=True)
    main = (host / "main.cpp").read_text(encoding="utf8")
    panel = (host / "local_ai_panel.hpp").read_text(encoding="utf8")

    def sub(text, key, value, n=1):
        if text.count(key) != n:
            raise ValueError("Unexpected AppShell interface " + key)
        return text.replace(key, value)

    panel = sub(
        panel,
        " using DataPicker=",
        """ std::string studio_prompt()const{return window_?read(Prompt):std::string{};}
 using DataPicker=""",
    )
    main = sub(
        main,
        'L"Survival Horror",L"SIM MAKE"}',
        'L"Survival Horror",L"SIM MAKE",L"Racing",L"FPS"}',
        5,
    )
    main = sub(
        main,
        "selected<0||selected>3",
        "selected<0||static_cast<size_t>(selected)>=mtb::sim_make::engines.size()",
    )
    main = sub(
        main,
        "choice<0||choice>3",
        "choice<0||static_cast<size_t>(choice)>=mtb::sim_make::engines.size()",
    )
    main = sub(
        main,
        "SendMessageW(sim_make_engine_control,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));",
        "if(SendMessageW(sim_make_engine_control,CB_GETCOUNT,0,0)<static_cast<LRESULT>(mtb::sim_make::engines.size()))SendMessageW(sim_make_engine_control,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));",
    )
    key = "static LRESULT CALLBACK proc_impl(HWND w,UINT m,WPARAM a,LPARAM b){"
    main = sub(
        main,
        key,
        """#include "studio_win.hpp"
#include "native160.hpp"
"""
        + key
        + """
 if(mtb160::handle(w,status_label,m,a,b,active_project_file.c_str(),resizing,[&](const wchar_t* path){
   studio::pending=path;
   SendMessageW(w,WM_COMMAND,MAKEWPARAM(161,BN_CLICKED),0);
   studio::pending.clear();
 }))return 0;
 if(m==WM_COMMAND && (LOWORD(a)==studio::menu||LOWORD(a)==studio::prompt)){
   studio::show(w,active_project_file,LOWORD(a)==studio::prompt?local_ai.studio_prompt():std::string{});
   return 0;
 }
""",
    )
    main = sub(
        main,
        "  ShowWindow(w,show);",
        """  studio::install(w);
  if(!mtb160::attach_menu(w))MessageBoxW(w,L"Could not install the Generators menu.",L"MASTER",MB_ICONERROR);
  ShowWindow(w,show);
  if(studio::startup())SendMessageW(w,WM_COMMAND,MAKEWPARAM(161,BN_CLICKED),0);""",
    )
    key = "   if(!GetOpenFileNameW(&dialog))return 0;\n   std::filesystem::path source(file);\n   if(!hybrid_engine.load_project_file(source))"
    main = sub(
        main,
        key,
        """   auto source=studio::consume();
   if(source.empty()){
     dialog.lpstrFilter=L"MTB V9 project\\0*.mtbx;*.mtb\\0All files\\0*.*\\0";
     if(!GetOpenFileNameW(&dialog))return 0;
     source=file;
   }
   if(!hybrid_engine.load_project_file(source))""",
    )
    core = stage(host, out)
    config = "#pragma once\n"
    for name, v in [
        ("PYTHON", python),
        ("UI", base / "studio_window.py"),
        ("BUILD", build),
        ("JOB", base / "live160.py"),
    ]:
        path = Path(v).resolve().as_posix()
        if '"' in path:
            raise ValueError("Unsupported build path")
        config += f'#define STUDIO_{name} L"{path}"\n'
    for name, s in [
        ("studio_config.hpp", config),
        ("main.cpp", main),
        ("local_ai_panel.hpp", panel),
    ]:
        (out / name).write_text(
            s.replace('"../Core/', '"' + core.as_posix() + "/"),
            encoding="utf8",
        )


if __name__ == "__main__":
    project(sys.argv[1], sys.executable, sys.argv[2])
