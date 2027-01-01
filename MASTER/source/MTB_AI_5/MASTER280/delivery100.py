"""Private side-by-side Studio tools installation. Does not install the editor."""

from pathlib import Path
import argparse, hashlib, os, sys, tempfile, zipfile

BASE = Path(__file__).resolve().parent
sys.path.insert(0, str(BASE))
from workspace100 import output, install, verify, fresh, need
from package_io import Package
from formats import kind, stream_kind
from media100 import MEDIA, PREFIX, add_media, check_media

PY = [
    "studio_window",
    "master80",
    "master120",
    "live160",
    "review200",
    "transfer240",
    "windows_host",
    "live90",
    "viewport90",
    "preview80",
    "prompt90",
    "files100",
    "workspace100",
    "budget100",
]
SOURCES = [
    "Master/studio100",
    "Export/export",
    "Export/package_io",
    "Export/formats",
    "Studio/integrations/ReCreate/recreate",
    "Studio/integrations/ReCreate/resources",
    "Studio/integrations/ReEdit/operations",
    "Studio/integrations/ReEdit/reedit",
]
TOOLS = [
    "mtb_generate",
    "mtb_preview200",
    "storage/mtb_project",
    "storage/mtb_preserve",
    "storage/mtb_reopen",
    "studio/integrations/ReCreate/rebuild60",
    "studio/integrations/ReEdit/edit70",
    "export/mtb_export",
    "export/mtb_player",
]


LAUNCHER = b'@echo off\r\npy -3.12 -I -B "%~dp0studio_window.py" "%~dp0bin" --files\r\n'


def check_payload(index):
    target = index["target"]
    need(index["kind"] == "studio-tools" and target in ("windows", "linux"), "Wrong kit")
    need(index["entry"] == "", "Unexpected tools entry")
    check_media(index)
    windows = target == "windows"
    expected = {PREFIX + path for path in MEDIA} if windows else set()
    ext = ".exe" if windows else ""
    expected.update("bin/" + path + ext for path in TOOLS)
    expected.update(path + ".py" for path in PY)
    expected.update("Source/integrations/" + path + ".py" for path in SOURCES)
    expected.add("Open-Studio.cmd")
    need(set(index["files"]) == expected, f"unexpected {target.title()} tools inventory")
    need(index["files"]["Open-Studio.cmd"] == [len(LAUNCHER), hashlib.sha256(LAUNCHER).hexdigest()],
         "Wrong private launcher")


def verify_tools(source):
    source = Path(source)
    index = verify(source)
    check_payload(index)
    target = index["target"]
    ext = ".exe" if target == "windows" else ""
    workers = ["bin/" + path + ext for path in TOOLS]
    if source.is_dir():
        for path in workers:
            need(kind(source / path) == target, "Tool format")
    else:
        with zipfile.ZipFile(source) as archive:
            for path in workers:
                with archive.open(path) as worker:
                    need(stream_kind(worker) == target, "Tool format")
    return index


def assemble(build, dest, config="Release", media_archive=None):
    build = Path(build).resolve()
    target = "windows" if os.name == "nt" else "linux"
    pkg = Package("studio-tools", target)
    for k in PY + ["Source/integrations/" + s for s in SOURCES]:
        path = k + ".py"
        pkg.add(path, BASE / path)
    ext = ".exe" if os.name == "nt" else ""
    for k in TOOLS:
        p = build / (k + ext)
        if not p.is_file():
            p = p.parent / config / p.name
        need(kind(p) == target, "Wrong native runtime")
        if k == "export/mtb_export":
            export_dir = p.parent
        pkg.add("bin/" + k + ext, p)
    pkg.add(
        "Open-Studio.cmd",
        LAUNCHER,
    )
    with tempfile.TemporaryDirectory(prefix="media100-") as scratch:
        if target == "windows":
            add_media(pkg, export_dir, scratch, media_archive)
        else:
            need(not media_archive, "Only Windows uses the Windows archive")
        check_payload(pkg.meta)
        return pkg.publish(output(dest, BASE, build))


def deploy(source, dest, digest):
    need(digest and len(digest) == 64, "Use the digest returned by the private build")
    ext = ".exe" if os.name == "nt" else ""
    with fresh(output(dest, BASE)) as tmp:
        d = install(source, tmp, digest)
        need(
            d["kind"] == "studio-tools"
            and d["target"] == ("windows" if ext else "linux"),
            "Wrong kit",
        )
        check_payload(d)
        for k in TOOLS:
            path = tmp / "bin" / (k + ext)
            need(kind(path) == d["target"], "Tool format")
            if not ext:
                path.chmod(0o755)
        verify(tmp)
    return dest


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("operation", choices=("pack", "install", "verify"))
    ap.add_argument("source", type=Path)
    ap.add_argument("destination", type=Path, nargs="?")
    ap.add_argument("--sha256")
    ap.add_argument("--media-archive", type=Path)
    a = ap.parse_args()
    if a.operation == "verify":
        index = verify_tools(a.source)
        print(index["kind"])
    elif a.destination is None:
        ap.error("New destination required")
    elif a.operation == "pack":
        print(assemble(a.source, a.destination, media_archive=a.media_archive))
    else:
        print(deploy(a.source, a.destination, a.sha256))
