"""Private native MASTER jobs. Stage, reopen and validate before exclusive publication."""

from pathlib import Path
import os, sys, re, json, shutil, secrets, types, tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from master80 import command, need, digest, routes, modes
from master120 import invoke, Project
from windows_host import exe
from package_io import fresh, regular, sha, name
from export import route as classify

protected = {".git", "verifiedweights", "ai", "learning", "weights"}


def safe(path):
    p = Path(path)
    need(p.is_absolute() and ".." not in p.parts, "absolute local path required")
    for part in (p, *p.parents):
        need(part.name.casefold() not in protected, "protected path")
        if os.path.lexists(part):
            need(
                not part.is_symlink()
                and not (getattr(part.lstat(), "st_file_attributes", 0) & 1024),
                "linked path",
            )
    return p


def tools_at(build):
    root = Path(build).resolve(strict=True)
    return types.SimpleNamespace(
        s=types.SimpleNamespace(
            gen=exe(root, "mtb_generate"), project=exe(root / "storage", "mtb_project")
        ),
        reader=exe(root / "storage", "mtb_reopen"),
        p=exe(root / "storage", "mtb_preserve"),
        export=exe(root / "export", "mtb_export"),
    )


def companions(src):
    paths = [
        src.with_name(src.name + ".editor.json"),
        src.parent / "Notices.txt",
        src.parent / "License.txt",
    ]
    out = {}
    for p in paths:
        if os.path.lexists(p):
            need(
                regular(p).stat().st_size <= (1 << 20 if p == paths[0] else 128 << 20),
                "oversize companion",
            )
            out[p] = sha(p)
    return out


def pin_source(tool, src):
    need(src.suffix.lower() in (".mtbx", ".mtb"), "unsupported input")
    proj = Project(tool, regular(src))
    aux = companions(src)

    def check():
        proj.check()
        need(companions(src) == aux, "project companions changed")

    return proj, aux, check


def previous(proj):
    ids = []
    for _, path, _ in proj.d["assets"]:
        if path.startswith("Generated/"):
            match = re.fullmatch(
                r"Generated/\d+-[a-z0-9]+-(?:native|ai|hybrid)-(\d+)/.+", path
            )
            need(match is not None, "unrecognised generated path")
            ids.append(int(match[1]))
    return max(ids, default=0)


def check_inventory(before, after, mode, key, take, stats):
    old = {a[0]: a for a in before.d["assets"]} if before else {}
    new = {a[0]: a for a in after.d["assets"]}
    need(len(new) == len(after.d["assets"]), "duplicate catalogue ID")
    if before:
        for k, a in old.items():
            need(
                new.get(k) == a and before.pins[a[1]] == after.pins.get(a[1]),
                "previous asset changed",
            )
        for k in ("players", "profile", "stage", "dialogue", "physics"):
            need(before.d[k] == after.d[k], "project state changed " + k)
        need(
            all(n in after.d["nodes"] for n in before.d["nodes"]),
            "edit history changed",
        )
    if mode == "copy":
        need(old == new, "unexpected asset in copy")
        return
    expected = routes if key == "all" else [key]
    groups = {r: set() for r in expected}
    for k, a in new.items():
        if k in old:
            continue
        info = classify(a)
        if not info and a[1] in (
            "Notices.txt",
            "License.txt",
            "Project.mtbx.editor.json",
        ):
            continue
        need(
            info and info[1] in groups and info[2] == mode, "unexpected engine or mode"
        )
        need(
            a[1].startswith("Generated/")
            and a[1].split("/")[1].endswith(f"-{info[1]}-{mode}-{take}"),
            "wrong take",
        )
        groups[info[1]].add(a[1])
    need(
        all(files and len(files) == stats[r]["files"] for r, files in groups.items()),
        "incomplete receipt",
    )


def run(build, host, mode, key, target, source=None, *, seed=None, size=None):
    t = tools_at(build)
    target = safe(target)
    name(target.name)
    need(target.parent.is_dir() and not os.path.lexists(target), "new folder required")
    need(
        not target.is_relative_to(Path(__file__).resolve().parent / "Source"),
        "source tree output",
    )
    copy = mode == "copy" and key == "save"
    need(copy or mode in modes and key in routes + ["all"], "invalid action")
    need(not copy or source, "select a saved source")
    before = None
    aux = {}
    take = 1
    stats = {}
    if source:
        source = safe(source)
        need(
            not target.resolve().is_relative_to(source.parent.resolve()),
            "destination within original project",
        )
        before, aux, check = pin_source(t.export, source)
        if not copy:
            take = previous(before) + 1
    with fresh(target) as pending:
        doc = pending / "Project.mtbx"
        if copy:
            pending.mkdir()
            command(t.s.project, "save-as", source, doc)
        else:
            invoke(
                t,
                pending,
                mode,
                key,
                size=size,
                seed=secrets.randbits(32) if seed is None else seed,
                source=source,
                take=take,
                host=host,
                stats=stats,
            )
        for path, h in aux.items():
            dest = pending / (
                "Project.mtbx.editor.json"
                if path.name == source.name + ".editor.json"
                else path.name
            )
            if not os.path.lexists(dest):
                with regular(path).open("rb") as a, dest.open("xb") as b:
                    shutil.copyfileobj(a, b)
            need(sha(dest) == h, "companion mismatch")
        after = Project(t.export, doc)
        if copy:
            command(t.reader, "strict" if before.d["sealed"] else "open", doc)
        check_inventory(before, after, mode, key, take, stats)
        after.check()
        if before:
            check()
    return dict(
        mode=mode,
        engine=key,
        take=take,
        results=stats,
        document=sha(target / "Project.mtbx"),
    )


def generate(m, folder, **kw):
    stats = {}
    doc = invoke(m, folder / "raw", host=m.attached, stats=stats, **kw)
    canonical = folder / "canonical"
    command(m.s.project, "export", doc, canonical)
    file = canonical / "Project.mtb"
    command(m.reader, "strict", file)
    return m.save(file, dict(action="generate", options=kw, results=stats, host=True))


if __name__ == "__main__":
    try:
        if len(sys.argv) == 4 and sys.argv[3] == "mcp":
            sys.path.insert(0, str(Path(__file__).resolve().parent / "StudyMCP"))
            import mtb_mcp

            mtb_mcp.serve(Path(sys.argv[1]), Path(sys.argv[2]))
        elif len(sys.argv) >= 4 and sys.argv[3].startswith("deliver-"):
            from transfer240 import dispatch

            if len(sys.argv) != 7:
                raise ValueError("A source and a new destination are required")
            print(json.dumps(dispatch(*sys.argv[1:]), sort_keys=True))
        elif len(sys.argv) >= 4 and sys.argv[3] == "preview":
            from review200 import review

            if len(sys.argv) != 6:
                raise ValueError("Select one preview file")
            report = review(sys.argv[1], sys.argv[2], sys.argv[4], sys.argv[5])
            if sys.argv[4] != "window":
                print(json.dumps(report, sort_keys=True))
        else:
            print(json.dumps(run(*sys.argv[1:]), sort_keys=True))
    except Exception as e:
        if os.name == "nt" and sys.argv[3:5] == ["preview", "window"]:
            import ctypes

            ctypes.windll.user32.MessageBoxW(
                None,
                "Could not preview this saved V9 project. " + str(e)[:240],
                "MASTER",
                16,
            )
        print("MASTER job stopped", str(e)[:500], file=sys.stderr)
        raise SystemExit(1)
