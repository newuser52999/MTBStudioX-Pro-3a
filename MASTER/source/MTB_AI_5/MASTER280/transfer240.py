"""Verified, exclusive V9 package operations for the desktop entry adapter."""

from pathlib import Path
import json, os, shutil, tempfile
from live160 import (
    tools_at,
    safe,
    protected,
    pin_source,
    run,
    command,
    need,
    exe,
    routes,
    classify,
)
from package_io import fresh, regular, name, sha, install, verify
from review200 import selection, raster, process, sha as pixels_hash


def allowed(relative):
    parts = Path(name(relative)).parts
    need(
        not any(part.casefold() in protected for part in parts),
        "Profile path in payload",
    )
    need(
        not relative.casefold().endswith(
            (".sqlite", ".safetensors", ".gguf", ".onnx", ".pt", ".ckpt", ".jsonl")
        ),
        "Private data in project",
    )


def room(directory, count):
    free = shutil.disk_usage(directory).free
    need(
        count >= 0 and free >= count + (32 << 20),
        "Insufficient space for a verified copy",
    )


def checked(t, file):
    project, aux, check = pin_source(t.export, file)
    for k in project.pins:
        allowed(k)
    command(t.reader, "strict" if project.d["sealed"] else "open", file)
    check()
    return project, check


def unpack(t, path, folder, pin):
    info = verify(path)
    need(
        info["kind"] == "editable" and info["target"] == "portable",
        "Editable ZIP required",
    )
    entry = Path(info["entry"])
    need(
        entry.parent == Path("Project") and entry.suffix.lower() in (".mtbx", ".mtb"),
        "Expected project entry",
    )
    for item in info["files"]:
        need(item.startswith("Project/"), "Unexpected package root")
        allowed(item)
    total = sum(item[0] for item in info["files"].values())
    room(folder.parent, total)
    need(install(path, folder, pin) == info, "Archive changed")
    project, check = checked(t, folder / entry)
    need(
        {"Project/" + p: h for p, h in project.pins.items()}
        == {p: h for p, (n, h) in info["files"].items()},
        "Unregistered package entry",
    )
    return project, check


def frames(build, host, device, pr, root, route=None):
    # Read only the transferred copies and bind each preview to the V9 inventory.
    generated = any(
        classify(a) and a[1].startswith("Generated/") for a in pr.d["assets"]
    )
    if not generated:
        need(
            device == "auto" and not route,
            "Physical verification needs generated content",
        )
        return dict(items=[], device=None, host=sha(host))
    rows = []
    inputs = []
    for engine, mode, take, key in selection(pr):
        if route and route != engine:
            continue
        file = regular(root / key)
        need(sha(file) == pr.pins[key], "Transferred resource differs")
        data = raster(file)
        inputs.append(data)
        rows.append(
            dict(
                engine=engine,
                mode=mode,
                take=take,
                resource=pr.pins[key],
                input=pixels_hash(data),
            )
        )
    need(rows, "No registered preview")
    info, images = process(exe(build, "mtb_preview200"), inputs, device)
    for row, image in zip(rows, images):
        row["output"] = pixels_hash(image)
    return dict(items=rows, device=info, host=sha(host))


def audit_assets(pr, route, folder, meta):
    need(meta["kind"] == "assets" and not meta["entry"], "Wrong package kind")
    cat = json.loads((folder / "Data/catalog.json").read_bytes())
    expected = {
        a[0]: ("Assets/" + a[1], list(classify(a)))
        for a in pr.d["assets"]
        if classify(a) and classify(a)[1] == route
    }
    actual = {r["id"]: (r["file"], r["route"]) for r in cat["assets"]}
    need(
        expected
        and cat["format"] == 9
        and len(actual) == len(cat["assets"])
        and actual == expected,
        "Partial or mixed asset selection",
    )
    files = {"Data/catalog.json"}
    for item, tag in expected.values():
        rel = item.removeprefix("Assets/")
        need(sha(folder / "Data" / item) == pr.pins[rel], "Asset mismatch")
        files.add("Data/" + item)
    for k in ("License.txt", "Notices.txt"):
        if k in pr.pins:
            need(sha(folder / k) == pr.pins[k], "Notice changed")
            files.add(k)
    need(set(meta["files"]) == files, "Unexpected asset package content")


def dispatch(build, host, mode, action, dest, source):
    build = Path(build).resolve(strict=True)
    t = tools_at(build)
    standalone = host is None
    host = regular(t.export if standalone else Path(host))
    backend = mode.removeprefix("deliver-")
    need(backend in ("cpu", "auto", "radeon"), "Unknown device")
    need(action in ("restore", "editable", *routes), "Unknown transfer")
    dst = safe(dest)
    src = regular(safe(source))
    name(dst.name)
    need(
        dst.parent.is_dir() and not os.path.lexists(dst), "An unused output is required"
    )
    need(
        not dst.resolve().is_relative_to(Path(__file__).resolve().parent / "Source"),
        "Output in source tree",
    )
    installed = t.s.gen if standalone else exe(host.parent / "Master80", t.s.gen.stem)
    watched = [
        host,
        installed,
        t.s.gen,
        t.reader,
        t.export,
        t.s.project,
        exe(build, "mtb_preview200"),
    ]
    pins = {p: sha(p) for p in watched}

    def unchanged():
        need(
            pins[t.s.gen] == pins[installed]
            and all(sha(p) == h for p, h in pins.items()),
            "Mixed programs",
        )

    unchanged()
    result = dict(action=action, generator=pins[installed])
    if action == "restore":
        need(src.suffix.lower() == ".zip", "Choose a ZIP")
        archive_pin = sha(src)
        with fresh(dst) as pending:
            with tempfile.TemporaryDirectory(dir=pending.parent) as stage:
                pr, check = unpack(t, src, Path(stage) / "readback", archive_pin)
                if pr.file.name == "Project.mtbx":
                    check()
                    os.rename(pr.root, pending)
                else:
                    room(
                        pending.parent,
                        sum((pr.root / k).stat().st_size for k in pr.pins),
                    )
                    run(build, host, "copy", "save", pending, pr.file)
                    check()
                restored, final = checked(t, pending / "Project.mtbx")
                for k, h in pr.pins.items():
                    if k == pr.file.name:
                        continue
                    wanted = (
                        "Project.mtbx.editor.json"
                        if k == pr.file.name + ".editor.json"
                        else k
                    )
                    need(restored.pins.get(wanted) == h, "Restored content changed")
                result.update(frames(build, host, backend, restored, pending))
                result.update(
                    document=sha(restored.file),
                    archive=archive_pin,
                    files=len(restored.pins),
                )
                final()
            unchanged()
            need(sha(src) == archive_pin, "Archive changed during restore")
        return result
    need(
        dst.suffix.lower() == ".zip"
        and not dst.resolve().is_relative_to(src.parent.resolve()),
        "Export outside the project as ZIP",
    )
    pr, check = checked(t, src)
    selective = action != "editable"
    pkg = pr.build(
        "assets" if selective else "editable", selection=action if selective else None
    )
    size = sum(v[0] for v in pkg.meta["files"].values())
    room(dst.parent, 2 * size)

    def readback(path):
        pin = sha(path)
        with tempfile.TemporaryDirectory(dir=path.parent) as temp:
            folder = Path(temp) / "offline"
            if selective:
                info = install(path, folder, pin)
                audit_assets(pr, action, folder, info)
                result.update(
                    frames(build, host, backend, pr, folder / "Data/Assets", action)
                )
                need(verify(folder) == info, "Asset readback changed")
            else:
                copy, final = unpack(t, path, folder, pin)
                need(
                    copy.d == pr.d and copy.pins == pr.pins,
                    "Project changed during relocation",
                )
                result.update(frames(build, host, backend, copy, copy.root))
                final()
        need(sha(path) == pin, "New package changed")
        check()
        unchanged()

    record = pkg.publish(dst, validate=readback)
    result.update(
        document=pr.pins[src.name], archive=record["sha256"], files=record["entries"]
    )
    return result
