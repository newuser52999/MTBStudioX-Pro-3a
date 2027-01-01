"""Local companion for a private, verified Windows build."""

from pathlib import Path
import sys, json, subprocess, os, concurrent.futures

sys.path.insert(0, str(Path(__file__).resolve().parent))
from windows_host import sha


def checked_tools(report, fixture=False):
    report = Path(report).resolve(strict=True)
    info = json.loads(report.read_text(encoding="utf8"))
    if info["fixture"] != fixture or len(info["routes"]) != 24:
        raise ValueError("Expected a completed host run")
    tools = {}
    for name in ("app", "project", "preserve", "worker"):
        path = Path(info[name]).resolve(strict=True)
        if (
            not path.is_relative_to(report.parent)
            or sha(path) != info["hashes"][str(path)]
        ):
            raise ValueError(f"Build changed. Recheck {name}.")
        tools[name] = path
    return tools


def run(cmd):
    p = subprocess.run(cmd, capture_output=True, timeout=900)
    if p.returncode:
        details = (p.stderr or p.stdout).decode(errors="replace")[-480:]
        raise ValueError(
            details
            or f"Process returned {p.returncode}. Check the project, mode and new destination."
        )


def submit(tools, out, mode, engine, source=None, model="", prompt="", save=False):
    out = Path(out).resolve()
    if out.exists() or not out.parent.is_dir():
        raise ValueError("Choose a new project folder in an existing directory.")
    doc = out / "Project.mtbx"
    if source:
        source = Path(source).resolve(strict=True)
        if out.is_relative_to(source.parent):
            raise ValueError("Keep the new folder outside the source project.")
        run([tools["project"], "verify", source])
    if save:
        if not source:
            raise ValueError("Choose a V9 project to copy.")
        if b"MTB/Preservation/1" in source.read_bytes():
            run([tools["preserve"], "verify", source])
        out.mkdir()
        run([tools["project"], "save-as", source, doc])
    else:
        cmd = [tools["app"], "--master80", out, mode, engine]
        if prompt:
            cmd.append(prompt)
        if source:
            cmd.extend(["--source", source])
        if model:
            cmd.extend(["--model", model])
        run(cmd)
    run([tools["project"], "verify", doc])
    if not save or b"MTB/Preservation/1" in doc.read_bytes():
        run([tools["preserve"], "verify", doc])
    return doc


def main(report):
    import tkinter as tk
    from tkinter import ttk, filedialog, messagebox

    root = tk.Tk()
    root.title("MTBStudioX Pro   /   MASTER 80")
    root.minsize(640, 420)
    main = ttk.Frame(root, padding=22)
    main.pack(fill="both", expand=True)
    main.columnconfigure(1, weight=1)
    ttk.Label(main, text="Create a V9 project", font=("Segoe UI", 18, "bold")).grid(
        row=0, column=0, columnspan=3, sticky="w", pady=(0, 16)
    )

    def field(row, label, values=(), initial=""):
        var = tk.StringVar(value=initial)
        ttk.Label(main, text=label).grid(
            row=row, column=0, sticky="w", pady=6, padx=(0, 16)
        )
        w = (
            ttk.Combobox(main, textvariable=var, values=values, state="readonly")
            if values
            else ttk.Entry(main, textvariable=var)
        )
        w.grid(row=row, column=1, sticky="ew", pady=5)
        return var

    source = field(1, "Source (optional)")
    out = field(2, "New project folder")
    mode = field(3, "Mode", ("native", "ai", "hybrid"), "hybrid")
    engine = field(
        4,
        "Engine",
        "all character shape text3d stage asset video movie music".split(),
        "all",
    )
    model = field(
        5,
        "Asset model",
        "default vessel turbine bolt nut coil knot wheel canister".split(),
        "default",
    )
    prompt = field(6, "Single-engine prompt")

    def pick():
        path = filedialog.askopenfilename(filetypes=[("MTB V9", "*.mtbx *.mtb")])
        if path:
            source.set(path)

    def folder():
        path = filedialog.askdirectory(mustexist=True)
        if path:
            out.set(str(Path(path) / "New Project"))

    ttk.Button(main, text="Browse", command=pick).grid(row=1, column=2, padx=(8, 0))
    ttk.Button(main, text="Parent folder", command=folder).grid(
        row=2, column=2, padx=(8, 0)
    )
    status = tk.StringVar(
        value="Choose a new folder. Leave the prompt empty for all engines."
    )
    ttk.Label(main, textvariable=status, wraplength=540).grid(
        row=7, column=0, columnspan=3, sticky="w", pady=18
    )
    buttons = ttk.Frame(main)
    buttons.grid(row=8, column=0, columnspan=3, sticky="e")
    pool = concurrent.futures.ThreadPoolExecutor(max_workers=1)

    def start(save):
        if not out.get().strip():
            return messagebox.showwarning("New project", "Select a new project folder.")
        for b in buttons.winfo_children():
            b.configure(state="disabled")
        status.set("Checking files and creating the V9 copy…")
        args = (
            out.get(),
            mode.get(),
            engine.get(),
            source.get(),
            "" if model.get() == "default" else model.get(),
            prompt.get().strip(),
            save,
        )

        def work():
            dest, mode_name, route, origin, form, text, copy = args
            return submit(
                checked_tools(report),
                dest,
                mode_name,
                route,
                origin,
                form.strip(),
                text,
                copy,
            )

        result = pool.submit(work)

        def finish():
            if not result.done():
                return root.after(120, finish)
            for b in buttons.winfo_children():
                b.configure(state="normal")
            try:
                doc = result.result()
                status.set("Verified " + str(doc))
                if messagebox.askyesno(
                    "V9 verified", "Open this project in the private MASTER build?"
                ):
                    subprocess.Popen([checked_tools(report)["app"], doc])
            except Exception as err:
                status.set("Check destination before retrying.")
                messagebox.showerror("Operation stopped", str(err))

        finish()

    ttk.Button(buttons, text="Save As", command=lambda: start(True)).pack(
        side="left", padx=6
    )
    ttk.Button(buttons, text="Generate", command=lambda: start(False)).pack(side="left")
    root.mainloop()
    pool.shutdown()


if __name__ == "__main__":
    main(sys.argv[1])
