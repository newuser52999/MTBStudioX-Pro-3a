"""Optional local desktop companion for the private Export build."""

import os, sys
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
from export import main as command, STUDIOS, ROUTES, ADAPTERS, PROFILES
from formats import SOUND, FILM, IMAGES
from package_io import need

HOST = "windows" if os.name == "nt" else "linux"
CHOICES = {
    "Editable project": "editable",
    "Assets": "assets",
    "Standalone platformer": "game",
    "Media": "media",
    "SDK content only": "handoff",
    "Verify package": "verify",
    "Install package": "install",
}
MEDIA = {
    "sdr": ".mp4",
    "pq": ".mkv",
    "lossless": ".mkv",
    "flac": ".flac",
    "opus": ".opus",
}


def options(mode):
    return {
        "editable": ("V9",),
        "game": (HOST, "steam-" + HOST) + (("steam-deck",) if HOST == "linux" else ()),
        "assets": ("all",) + tuple("studio-" + v for v in STUDIOS) + ROUTES,
        "media": PROFILES,
        "handoff": tuple(ADAPTERS),
    }.get(mode, ("ZIP",))


def execute(bin_dir, mode, src, dest, choice, resource, sdl):
    need(choice in options(mode), "Select an output type")
    need(src, "Choose a project or archive")
    args = ["--bin", str(bin_dir), mode, src]
    if mode != "verify":
        need(dest, "Choose a new output outside your project")
        args.append(dest)
    if mode == "game" or mode == "handoff":
        args += ["--target", choice]
    if mode == "game" and HOST == "windows":
        need(sdl, "Select your x64 SDL2.dll")
        args += ["--sdl", sdl]
    if mode == "assets" and choice != "all":
        args += ["--select", choice]
    if mode == "media":
        need(resource, "Select a registered media file")
        args += ["--profile", choice, "--resource", resource]
    return command(args)


def window(bin_dir):
    import tkinter as tk
    from tkinter import ttk, filedialog

    root = tk.Tk()
    root.title("MTBSTUDIOX    /    Export")
    root.minsize(740, 414)
    body = ttk.Frame(root, padding=26)
    body.pack(fill="both", expand=True)
    body.columnconfigure(1, weight=1)
    ttk.Label(
        body, text="Mtb Save, Reopen and Export", font=("Segoe UI", 17, "bold")
    ).grid(row=0, column=0, columnspan=3, sticky="w", pady=(0, 16))
    mode, choice, src, dest, resource, sdl = [tk.StringVar() for _ in range(6)]

    def row(i, label, v, choices=None, action=None):
        lab = ttk.Label(body, text=label)
        lab.grid(row=i, column=0, sticky="w", padx=(0, 16))
        widget = (
            ttk.Combobox(body, textvariable=v, state="readonly", values=choices)
            if choices is not None
            else ttk.Entry(body, textvariable=v)
        )
        widget.grid(row=i, column=1, sticky="ew", pady=7)
        if action:
            ttk.Button(body, text="Browse…", command=action).grid(
                row=i, column=2, padx=(10, 0)
            )
        return widget

    def select_file(var, title):
        path = filedialog.askopenfilename(title=title)
        if path:
            var.set(path)

    def select_output():
        op = CHOICES[mode.get()]
        suffix = MEDIA[choice.get()] if op == "media" else ".zip"
        path = filedialog.asksaveasfilename(
            title="New folder name" if op == "install" else "New output",
            defaultextension="" if op == "install" else suffix,
        )
        if path:
            dest.set(path)

    kind = row(1, "Export type", mode, tuple(CHOICES))
    mode.set(next(iter(CHOICES)))
    presets = row(2, "Selection", choice, ())
    row(
        3,
        "Source",
        src,
        action=lambda: select_file(src, "V9 file, Studio80.json or package ZIP"),
    )
    row(4, "Destination", dest, action=select_output)
    files = row(5, "Media file", resource, ())
    if HOST == "windows":
        row(
            6,
            "Windows runtime",
            sdl,
            action=lambda: select_file(sdl, "Choose SDL2.dll"),
        )
    status = tk.StringVar(
        value="Use a new destination outside your project. Existing files stay in place."
    )
    ttk.Label(body, textvariable=status, wraplength=665, justify="left").grid(
        row=8, columnspan=3, sticky="w", pady=(16, 0)
    )
    actions = ttk.Frame(body)
    actions.grid(row=7, columnspan=3, sticky="we", pady=(12, 0))
    bar = ttk.Progressbar(actions, mode="indeterminate")
    bar.pack(side="left", expand=True, fill="x", padx=(0, 10))
    pool = ThreadPoolExecutor(1)
    state = {"busy": False}

    def run(scan=False):
        if state["busy"]:
            return
        op = CHOICES[mode.get()]
        args = (
            bin_dir,
            op,
            src.get(),
            dest.get(),
            choice.get(),
            resource.get(),
            sdl.get(),
        )

        def load():
            info = command(["--bin", str(bin_dir), "inspect", args[2]])
            return [
                a[1]
                for a in info["assets"]
                if Path(a[1]).suffix.lower() in SOUND | FILM | IMAGES
            ]

        job = pool.submit(load) if scan else pool.submit(execute, *args)
        state["busy"] = True
        status.set("Working locally…")
        bar.start()
        for w in buttons:
            w.configure(state="disabled")

        def poll():
            if not job.done():
                root.after(100, poll)
                return
            state["busy"] = False
            bar.stop()
            for w in buttons:
                w.configure(state="normal")
            try:
                result = job.result()
                if scan:
                    if src.get() != args[2]:
                        raise ValueError("Source changed. Scan again.")
                    files.configure(values=result)
                    resource.set(result[0] if result else "")
                    status.set(f"{len(result)} registered media files")
                else:
                    status.set(
                        "Verified  •  "
                        + (args[2] if op == "verify" else args[3])
                        + "\n"
                        + result.get("sha256", result.get("codec_name", ""))
                    )
            except Exception as e:
                status.set("Stopped  •  " + str(e)[:340])

        root.after(100, poll)

    buttons = (
        ttk.Button(actions, text="Scan media", command=lambda: run(True)),
        ttk.Button(actions, text="Run", command=run),
    )
    for w in buttons:
        w.pack(side="left", padx=5)

    def reset(event=None):
        values = options(CHOICES[mode.get()])
        presets.configure(values=values)
        choice.set(values[0])
        dest.set("")

    kind.bind("<<ComboboxSelected>>", reset)
    presets.bind("<<ComboboxSelected>>", lambda e: dest.set(""))
    src.trace_add("write", lambda *_: (files.configure(values=()), resource.set("")))

    def close():
        if state["busy"]:
            status.set("Waiting for the current operation to finish.")
            return
        pool.shutdown()
        root.destroy()

    root.protocol("WM_DELETE_WINDOW", close)
    reset()
    root.mainloop()


if __name__ == "__main__":
    window(Path(sys.argv[1]).absolute())
