# © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
"""Local export entry point. Never executes players supplied inside packages."""

import argparse, json, os, sys, re, tempfile
from pathlib import Path
from package_io import (
    Package,
    need,
    regular,
    sha,
    name,
    unique,
    encoded,
    install,
    verify,
)
from formats import run, validate, category, kind, convert, media_tools, PROFILES

ADAPTERS = {
    "android": "app/src/main/assets/MTB",
    "xbox": "Content/MTB",
    "playstation": "Content/MTB",
    "switch": "romfs/MTB",
    "switch2": "romfs/MTB",
}
DESKTOP = ("linux", "windows", "steam-linux", "steam-windows", "steam-deck")
ROUTES = ("character", "shape", "text3d", "stage", "asset", "video", "movie", "music")
STUDIOS = ("game", "asset3d", "animation", "movie", "simulation")
MODES = ("native", "ai", "hybrid")


DISTRIBUTION = ("Notices.txt", "License.txt")


def route(a):
    m = re.fullmatch(r"MTB/([0-4])/([0-7])/([0-2])/(.+)", a[2])
    return (STUDIOS[int(m[1])], ROUTES[int(m[2])], MODES[int(m[3])]) if m else None


def inspect(tool, file):
    regular(file)
    with file.open("rb") as f:
        need(f.readline(64).rstrip(b"\r\n") == b"MTBHYBRID 9", "V9 required")
    d = json.loads(run([regular(tool), "inspect", file]))
    need(d["format"] == 9 and file.name in d["files"], "V9 inventory")
    unique(d["files"])
    for k, h in d["files"].items():
        need(sha(file.parent / k) == h, "project changed " + k)
    for a in d["assets"]:
        need(a[1] in d["files"], "unresolved asset")
    return d


def launch(player, work):
    env = {
        k: v
        for k, v in os.environ.items()
        if k.upper() in ("SYSTEMROOT", "WINDIR", "TEMP", "TMP")
    }
    env.update(
        SDL_VIDEODRIVER="dummy",
        SDL_AUDIODRIVER="dummy",
        HOME=str(work),
        USERPROFILE=str(work),
        XDG_CONFIG_HOME=str(work),
        XDG_DATA_HOME=str(work),
    )
    result = (
        run([player.absolute(), "--test"], env=env, cwd=work, timeout=90)
        .decode()
        .strip()
    )
    need(result.startswith("frames=60 "), "incomplete test")
    return result


def subtitles(cues, locale):
    def stamp(ms):
        h, m = divmod(ms, 3600000)
        m, s = divmod(m, 60000)
        return f"{h:02}:{m:02}:{s//1000:02}.{s%1000:03}"

    out = ["WEBVTT", ""]
    for start, end, lang, text, _ in sorted(cues):
        if lang == locale:
            text = text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
            out.extend(
                [stamp(start) + " --> " + stamp(end), " ".join(text.splitlines()), ""]
            )
    return ("\n".join(out) + "\n").encode()


class Project:
    def __init__(self, tool, file):
        self.tool = tool.absolute()
        self.file = file.absolute()
        self.state = None
        if self.file.name == "Studio80.json":
            state = regular(self.file)
            need(state.stat().st_size < 16 << 20, "oversize history")
            self.state = state, sha(state)
            history = json.loads(state.read_bytes())
            i = history["cursor"]
            need(
                history["version"] == 9
                and type(i) is int
                and 0 <= i < len(history["history"]),
                "invalid MASTER revision",
            )
            row = history["history"][i]
            folder = name(row["folder"])
            need(
                folder.startswith("take-") and "/" not in folder, "invalid MASTER take"
            )
            self.file = state.parent / folder / "Project.mtb"
            need(
                sha(self.file.parent / "MTB_RECORE_SHA256") == row["seal"],
                "MASTER receipt differs",
            )
        self.root = self.file.parent
        self.workspace = self.state[0].parent if self.state else self.root
        self.d = inspect(self.tool, self.file)
        self.pins = dict(self.d["files"])
        self.absent = set()
        for filename in (*DISTRIBUTION, self.file.name + ".editor.json"):
            extra = self.root / filename
            if os.path.lexists(extra):
                self.pins.setdefault(filename, sha(extra))
            else:
                self.absent.add(filename)
        unique(self.pins)

    def check(self):
        if self.state:
            need(sha(self.state[0]) == self.state[1], "MASTER revision changed")
        for k in self.absent:
            need(not os.path.lexists(self.root / k), "new companion " + k)
        for k, h in self.pins.items():
            need(sha(self.root / k) == h, "changed source " + k)

    def media(self, key, dest, profile, size=None, frames=None):
        need(
            not dest.resolve().is_relative_to(self.workspace.resolve()),
            "media output inside project",
        )
        need(key in {a[1] for a in self.d["assets"]}, "unregistered media")
        self.check()
        return convert(
            self.root / key,
            dest,
            profile,
            size,
            frames,
            self.check,
            media_tools(self.tool.parent),
        )

    def build(
        self, mode, target=None, selection=None, player=None, sdl=None, model=None
    ):
        self.check()
        need(mode in ("editable", "assets", "game", "handoff"), "unsupported operation")
        need(not selection or mode == "assets", "selection requires assets mode")
        need(mode == "game" or not (player or sdl), "runtime only for game")
        need(
            (mode in ("assets", "editable") and not target)
            or (mode == "game" and target in DESKTOP)
            or (mode == "handoff" and target in ADAPTERS),
            "unsupported target",
        )
        pkg = Package(mode, target or "portable")
        d = self.d
        if mode == "editable":
            need(not model, "keep model packages separate")
            for k, h in self.pins.items():
                pkg.add("Project/" + k, self.root / k, h)
            pkg.meta["entry"] = "Project/" + self.file.name
            return pkg
        prefix = ADAPTERS.get(target, "Data") + "/"
        if mode == "game":
            need(
                d["profile"] == 1 and d["players"] == 1 and d["playable"],
                "requires a playable single-player Platformer project",
            )
            win = target.endswith("windows")
            need(
                player is not None and kind(player) == ("windows" if win else "linux"),
                "player target mismatch",
            )
            exe = "MTBPlayer.exe" if win else "MTBPlayer"
            pkg.add(exe, player)
            pkg.meta["entry"] = exe
            pkg.meta["runtime"] = "SDL2.dll" if win else "system libSDL2-2.0.so.0"
            if win:
                need(sdl and kind(sdl) == "dll", "x64 SDL2.dll required")
                pkg.add("SDL2.dll", sdl)
            else:
                need(not sdl, "no Windows DLL on Linux")
            if target.startswith("steam"):
                pkg.add(
                    "steam/launch.vdf",
                    (
                        '"launch"\n{\n "0"\n {\n  "executable" "'
                        + exe
                        + '"\n  "config" { "oslist" "'
                        + ("windows" if win else "linux")
                        + '" }\n }\n}\n'
                    ).encode(),
                )
        elif mode == "handoff":
            pkg.meta.update(signed=False, requiresSDK=True, contentRoot=prefix)
        if mode in ("handoff", "game"):
            pkg.add(prefix + "level.stage", d["stage"].encode())
        # ReCreate registers legal text and editor state in the V80 catalogue.
        # Preserve notices once. Never feed editor settings to runtime consumers.
        for notice in DISTRIBUTION:
            if notice in self.pins:
                pkg.add(notice, self.root / notice, self.pins[notice])
        runtime_assets = [
            a
            for a in d["assets"]
            if a[1] not in DISTRIBUTION and not a[1].casefold().endswith(".editor.json")
        ]
        assets = runtime_assets
        nodes = d["nodes"]
        if selection:
            studio = (
                selection.startswith("studio-")
                or selection in STUDIOS
                and selection not in ROUTES
            )
            selection = selection.removeprefix("studio-")
            need(selection in (STUDIOS if studio else ROUTES), "unknown selection")
            if selection == "simulation":
                # Walk the dependency graph with a visited set. Links may form cycles.
                lookup = {n["id"]: n for n in nodes}
                pending = [n["id"] for n in nodes if 46 <= n["kind"] <= 50]
                ids = set()
                while pending:
                    key = pending.pop()
                    if key == "0" or key in ids:
                        continue
                    need(key in lookup, "incomplete simulation dependency")
                    ids.add(key)
                    record = lookup[key]
                    pending.extend([record["parent"], *record["links"]])
                nodes = [n for n in nodes if n["id"] in ids]
                wanted = {i for n in nodes for i in n["assets"]}
                assets = [
                    a
                    for a in assets
                    if a[0] in wanted
                    or a[1].lower().endswith(".mtbxstate")
                    or (route(a) and route(a)[0] == "simulation")
                ]
                need(nodes or assets, "no simulation content")
            else:
                assets = [
                    a
                    for a in assets
                    if route(a) and selection == route(a)[0 if studio else 1]
                ]
                need(assets, "no matching registered content")
                nodes = []

            # All outputs from a selected generator take share its companion files.
            def group(a):
                return (route(a), Path(a[1]).parent)

            groups = {group(a) for a in assets if route(a)}
            included = {a[0] for a in assets}
            assets = [
                a for a in runtime_assets if a[0] in included or group(a) in groups
            ]
        ids = {a[0] for a in assets}
        keys = {a[1] for a in assets}
        descriptors = {k for k in keys if Path(k).name == "category.mtb"}
        validate(self.root, keys - descriptors)
        catalog = []
        copied = set()
        for a in assets:
            ident, k, _ = a
            key = "Assets/" + k
            if k in descriptors:
                key = "Categories/" + self.pins[k] + ".json"
            if k.lower().endswith(".mtbxstate"):
                key = "Physics/" + self.pins[k] + ".mtbxstate"
            if key not in copied:
                if k in descriptors:
                    pkg.add(prefix + key, encoded(category(self.root / k)))
                else:
                    pkg.add(prefix + key, self.root / k, self.pins[k])
                copied.add(key)
            catalog.append({"id": ident, "file": key, "route": route(a)})
        nodeids = {n["id"] for n in nodes}
        for n in nodes:
            need(
                set(n["assets"]) <= ids
                and set(n["links"]) <= nodeids
                and (n["parent"] == "0" or n["parent"] in nodeids),
                "runtime graph depends on excluded record",
            )
        if not selection or (selection == "movie" and studio):
            for locale in sorted({c[2] for c in d["dialogue"]}):
                need(re.fullmatch("[a-zA-Z0-9_-]{0,32}", locale), "subtitle locale")
                pkg.add(
                    prefix + "Dialogue/" + (locale or "default") + ".vtt",
                    subtitles(d["dialogue"], locale),
                )
        pkg.add(
            prefix + "catalog.json",
            encoded(
                {
                    "format": 9,
                    "assets": catalog,
                    "nodes": nodes,
                    "profile": d["profile"],
                    "localPlayers": d["players"],
                }
            ),
        )
        if model:
            f, pin, license_file = model
            need(
                f.suffix.lower() == ".onnx"
                and re.fullmatch("[0-9a-f]{64}", pin)
                and license_file.name.lower().endswith(".txt")
                and 0 < license_file.stat().st_size <= (1 << 20),
                "redistributable ONNX requires SHA256 and licence text",
            )
            for path in (f, license_file):
                need(
                    not set(p.casefold() for p in path.resolve().parts)
                    & {"learning", "ai", "verifiedweights", "weights", "appdata"},
                    "profile export denied",
                )
            pkg.add(prefix + "Inference/" + pin + ".onnx", f, pin)
            pkg.add(prefix + "Inference/LICENSE.txt", license_file)
        return pkg

    def publish(self, dest, prior=None, preflight=None, **kwargs):
        need(
            not dest.resolve().is_relative_to(self.workspace.resolve()),
            "output must be outside project",
        )
        pkg = self.build(**kwargs)
        if preflight:
            preflight(pkg)
        result = {}

        def check(out):
            mode = pkg.meta["kind"]
            native = "windows" if os.name == "nt" else "linux"
            if (
                mode == "editable"
                or mode == "game"
                and kind(kwargs["player"]) == native
            ):
                with tempfile.TemporaryDirectory() as t:
                    dest = Path(t) / "Relocated"
                    install(out, dest)
                    entry = dest / pkg.meta["entry"]
                    if mode == "editable":
                        need(
                            inspect(self.tool, entry) == self.d,
                            "relocation changed project",
                        )
                        result["reopened"] = True
                    else:
                        need(sha(entry) == sha(kwargs["player"]), "player changed")
                        result["launch"] = launch(entry, Path(t))
            self.check()

        return {**pkg.publish(dest, prior, check), **result}


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument("--bin", type=Path, default=Path.cwd())
    commands = a.add_subparsers(dest="mode", required=True)
    for mode in (
        "game",
        "assets",
        "editable",
        "handoff",
        "media",
        "inspect",
        "install",
        "verify",
    ):
        s = commands.add_parser(mode)
        s.add_argument("source", type=Path)
        if mode not in ("inspect", "verify"):
            s.add_argument("out", type=Path)
        if mode in ("game", "assets", "editable", "handoff"):
            s.add_argument("--prior", type=Path, help="verified prior installation")
        if mode in ("game", "assets", "handoff"):
            s.add_argument(
                "--redistributable-model",
                nargs=3,
                metavar=("ONNX", "SHA256", "LICENCE"),
            )
        if mode == "game":
            s.add_argument("--sdl", type=Path)
            s.add_argument("--target", choices=DESKTOP, required=True)
        if mode == "assets":
            s.add_argument(
                "--select",
                choices=sorted(
                    set(STUDIOS + ROUTES + tuple("studio-" + s for s in STUDIOS))
                ),
            )
        if mode == "handoff":
            s.add_argument("--target", choices=ADAPTERS, required=True)
        if mode == "install":
            s.add_argument("--sha256")
        if mode == "media":
            s.add_argument("--resource", required=True)
            s.add_argument("--profile", choices=PROFILES, required=True)
            s.add_argument("--size", nargs=2, type=int)
            s.add_argument("--frames", type=int)
    args = a.parse_args(argv)
    op = args.mode
    if op in ("install", "verify"):
        d = (
            install(args.source, args.out, args.sha256)
            if op == "install"
            else verify(args.source)
        )
        return {k: v for k, v in d.items() if k != "files"} | {
            "entries": len(d["files"])
        }
    project = Project(
        args.bin / ("mtb_export.exe" if os.name == "nt" else "mtb_export"), args.source
    )
    if op == "inspect":
        return {
            k: v
            for k, v in project.d.items()
            if k not in ("nodes", "dialogue", "stage", "files")
        }
    if op == "media":
        need(
            not args.out.resolve().is_relative_to(project.workspace.resolve()),
            "output must be outside project",
        )
        return project.media(
            args.resource, args.out, args.profile, args.size, args.frames
        )
    model = getattr(args, "redistributable_model", None)
    if model:
        model = Path(model[0]), model[1], Path(model[2])
    target = getattr(args, "target", None)
    player = (
        args.bin / ("mtb_player.exe" if target.endswith("windows") else "mtb_player")
        if op == "game"
        else None
    )
    return project.publish(
        args.out,
        args.prior,
        mode=op,
        player=player,
        model=model,
        target=target,
        sdl=getattr(args, "sdl", None),
        selection=getattr(args, "select", None),
    )


if __name__ == "__main__":
    try:
        print(json.dumps(main(), ensure_ascii=True))
    except Exception as exc:
        sys.exit("Export stopped. " + str(exc))
