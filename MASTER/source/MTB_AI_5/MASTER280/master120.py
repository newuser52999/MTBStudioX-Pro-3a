"""One V9 catalogue for generator takes, history, Save As and export."""

from pathlib import Path
import sys, os, tempfile, re, subprocess, shutil, json
from windows_host import exe
from master80 import command, need, digest, contents, routes, modes, regular

sys.path.insert(0, str(Path(__file__).resolve().parent / "Source/integrations/Export"))
from export import Project
from package_io import verify as verify_package


def outside(m, target):
    target = Path(target).absolute()
    need(
        target.parent.is_dir()
        and not os.path.lexists(target)
        and not target.resolve().is_relative_to(m.folder.resolve())
        and all(
            regular(p)
            and p.name.casefold()
            not in ("ai", "verifiedweights", "weights", "learning", ".git")
            for p in target.parents
        ),
        "Choose an unused location outside the workspace and profiles",
    )
    return target


def save_as(m, target):
    root = m.verify()
    need(digest(m.state) == m.baseline, "Reopen the changed workspace")
    target = outside(m, target)
    need(target.suffix.lower() == ".mtbx", "Use a new .mtbx filename")
    command(m.s.project, "save-as", root / "Project.mtb", target)
    command(m.reader, "open", target)
    if (root / "Preservation").exists():
        command(m.p, "verify", target)
    need(
        all(digest(target.parent / p) == h for p, h in contents(root).items()),
        "Save As resource mismatch",
    )
    m.verify()
    return target


def publish(m, target, selection=None):
    m.verify()
    target = outside(m, target)
    need(target.suffix.lower() == ".zip", "Choose a .zip file")
    need(digest(m.state) == m.baseline, "Reopen the changed workspace")
    proj = Project(exe(m.build / "export", "mtb_export"), m.state)
    proj.publish(
        target, mode="assets" if selection else "editable", selection=selection
    )
    verify_package(target)
    m.verify()
    return target


def invoke(
    m,
    out,
    mode,
    route,
    seed=42,
    prompt=None,
    size=None,
    source=None,
    take=1,
    host=None,
    model="",
    surface="",
    uv="",
    stats=None,
):
    need(mode in modes and route in routes + ["all"], "Invalid generator")
    args = [out, mode, route]
    if prompt:
        need(
            route in routes[2:] and not prompt.startswith("--"),
            "Unsupported generator brief",
        )
        args.append(prompt)
    if size is not None:
        need(route == "character", "Character size only")
        args += ["--size", str(size)]
    args += ["--seed", str(seed), "--take", str(take)]
    for k, v in [
        ("source", source),
        ("model", model),
        ("surface", surface),
        ("uv", uv),
    ]:
        if v:
            args += ["--" + k, v]
    if host:
        host = Path(host).resolve(strict=True)
        staged = host.parent / "Master80" / m.s.gen.name
        need(staged.is_file() and digest(staged) == digest(m.s.gen), "Worker mismatch")
        log = command(host, "--master80", *args)
    else:
        log = command(m.s.gen, *args, "--windows")
    if stats is not None:
        rows = re.findall(
            r"^(\w+) files=(\d+) accepted=(\d+) fallback=([01])", log, re.M
        )
        need(
            [r[0] for r in rows] == (routes if route == "all" else [route]),
            "incomplete host receipt",
        )
        for k, count, learned, fallback in rows:
            need(
                int(count) > 0
                and (mode != "native" or int(learned) == 0)
                and (mode != "ai" or int(learned) > 0)
                and int(fallback) == int(mode == "hybrid" and int(learned) == 0),
                "inconsistent engine receipt",
            )
            stats[k] = dict(
                files=int(count), learned=int(learned), fallback=bool(int(fallback))
            )
    doc = out / "Project.mtbx"
    command(m.reader, "strict", doc)
    command(m.p, "verify", doc)
    return doc


def extend(m, **opts):
    root = m.verify()
    before = contents(root)
    need(digest(m.state) == m.baseline, "Workspace changed")
    ids = [
        int(a.rsplit("-", 1)[1])
        for a in m.takes()
        if re.fullmatch(r"\d+-[a-z0-9]+-(?:native|ai|hybrid)-\d+", a)
    ]
    take = max(ids, default=0) + 1
    with tempfile.TemporaryDirectory(dir=m.folder) as td:
        tmp = Path(td)
        receipt = {}
        doc = invoke(
            m,
            tmp / "extended",
            source=root / "Project.mtb",
            take=take,
            host=m.attached,
            stats=receipt,
            **opts,
        )
        copied = tmp / "copy"
        command(m.s.project, "export", doc, copied)
        canonical = copied / "Project.mtb"
        command(m.reader, "strict", canonical)
        need(
            all(digest(copied / p) == h for p, h in before.items()),
            "Earlier resource changed",
        )
        expected = dict(before)
        for engine, row in receipt.items():
            suffix = f"-{engine}-{opts['mode']}-{take}"
            groups = [
                d for d in (copied / "Generated").iterdir() if d.name.endswith(suffix)
            ]
            need(len(groups) == 1, "Missing or duplicate take")
            files = list(groups[0].iterdir())
            need(len(files) == row["files"], "Incomplete generator receipt")
            for f in files:
                key = f.relative_to(copied).as_posix()
                need(
                    key not in expected
                    and regular(f)
                    and f.is_file()
                    and f.stat().st_size,
                    "Reused or empty generated resource",
                )
                expected[key] = digest(f)
        m.verify()
        need(digest(m.state) == m.baseline, "Workspace changed during generation")
        return m.save(
            canonical,
            dict(action="extend", take=take, options=opts, results=receipt),
            expected,
        )
