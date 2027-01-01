"""Exercise the existing project window and installed tool kit with V200 output."""
import copy
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parent))
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
from live90 import Window, W
from master80 import Master, command, need, digest
from windows_host import exe
from workspace100 import Workspace, signature, verify
from delivery100 import assemble, deploy, check_payload, verify_tools, LAUNCHER, PY, SOURCES, TOOLS
from package_io import Package
from media100 import MEDIA, PREFIX


def inventory():
    # Test the path policy only. Actual worker and media bytes are checked separately.
    names = {"Open-Studio.cmd"}
    names.update(PREFIX + k for k in MEDIA)
    names.update("bin/" + k + ".exe" for k in TOOLS)
    names.update(k + ".py" for k in PY)
    names.update("Source/integrations/" + k + ".py" for k in SOURCES)
    index = dict(kind="studio-tools", target="windows", entry="",
                 files={k: [0, MEDIA.get(k[len(PREFIX):], "")] for k in names})
    index["files"]["Open-Studio.cmd"] = [len(LAUNCHER), hashlib.sha256(LAUNCHER).hexdigest()]
    check_payload(index)
    for path in ("bin/export/nvcuda.dll", "extra/encoder.exe", "another.py", "foo/ffprobe.exe"):
        extra = copy.deepcopy(index)
        extra["files"][path] = [0, "0" * 64]
        try:
            check_payload(extra)
        except ValueError:
            continue
        raise RuntimeError("Unexpectedly admitted " + path)
    print("PASS Windows inventory and four rejected extras")


def invalid_kits(root):
    # Real, self-consistent archives. All data are inert and never executed.
    cases = [
        ("game", "windows", "", None, "Wrong kit"),
        ("studio-tools", "portable", "", None, "Wrong kit"),
        ("studio-tools", "linux", "Open-Studio.cmd", None, "Unexpected tools entry"),
        ("studio-tools", "linux", "", "extra", "unexpected Linux"),
        ("studio-tools", "linux", "", "launcher", "Wrong private launcher"),
        ("studio-tools", "linux", "", None, "expected x64"),
    ]
    for num, (kind, target, entry, variant, expected) in enumerate(cases):
        pkg = Package(kind, target)
        pkg.meta["entry"] = entry
        for tool in TOOLS:
            pkg.add("bin/" + tool, b"invalid worker")
        for script in PY + ["Source/integrations/" + k for k in SOURCES]:
            pkg.add(script + ".py", b"")
        pkg.add("Open-Studio.cmd", b"" if variant == "launcher" else LAUNCHER)
        if variant == "extra":
            pkg.add("bin/export/nvcuda.dll", b"unexpected")
        path = root / f"invalid-{num}.zip"
        result = pkg.publish(path)
        dest = root / f"invalid-{num}"
        try:
            verify_tools(path)
        except ValueError as error:
            need(expected in str(error), str(error))
        else:
            raise AssertionError("Verified invalid kit " + str(num))
        try:
            deploy(path, dest, result["sha256"])
        except ValueError:
            need(not dest.exists(), "Partial deployment")
        else:
            raise AssertionError("Deployed invalid kit " + str(num))
    print("PASS six invalid ZIPs refused by verification and installation")


def wait(app, dialog):
    deadline = time.monotonic() + 240
    while dialog.job is not None:
        app.processEvents()
        time.sleep(0.01)
        need(time.monotonic() < deadline, "Project action timed out")
    need(dialog.last is not None, "Project action did not finish")
    return dialog.last


def test(build, t):
    host = exe(build / "host", "mtbstudiox_pro")
    source = t / "Source"
    command(host, "--master160", "48201", source)
    doc = source / "Project.mtbx"
    m = Master(build, t / "Studio")
    w = Workspace(build, m)
    old = w.open(doc)
    licence = source / "License.txt"
    need(not licence.exists(), "Unexpected input licence")
    licence.write_bytes(b"Local test licence\n")
    try:
        old.check()
    except ValueError as error:
        need("new companion" in str(error), "Wrong input error")
    else:
        raise ValueError("Accepted licence change")
    before = signature(w.open(doc))
    expected = digest(licence)
    revision = w.reopen(doc)
    need(digest(revision / licence.name) == expected, "ReCreate lost licence")
    m.verify()
    app = W.QApplication.instance() or W.QApplication([])
    args = SimpleNamespace(build=build, source=str(doc), host="", prompt="", config="Release")
    win = Window(args, m)
    win.show()
    win.buttons["Project files"].click()
    app.processEvents()
    d = win.files_window
    need(d.isVisible() and d.isModal(), "Missing project window")
    d.scan.click()
    need(wait(app, d)[0]["format"] == 9, "Wrong V9 format")
    d.action.setCurrentIndex(1)
    saved = t / "Qt copy"
    d.dest.setText(str(saved))
    d.go.click()
    copy_doc = wait(app, d)
    d.close()
    win.close()
    app.processEvents()
    source.rename(t / "offline")
    need(signature(w.open(copy_doc)) == before, "Save As changed resources")
    need(digest(saved / licence.name) == expected, "Missing licence in copy")
    def preview(file):
        return json.loads(command(host, "--master160", "48303", file))["items"]
    first = preview(copy_doc)
    need(len(first) == 1 and first[0]["engine"] == "shape", "Wrong saved preview")
    receipt = w.export(copy_doc, t / "edit.zip", "editable")
    saved.rename(t / "offline copy")
    info = w.install(t / "edit.zip", t / "Reopened", receipt["sha256"])
    reopened = t / "Reopened" / info["entry"]
    need(signature(w.open(reopened)) == before and preview(reopened) == first,
         "Installed preview or dependencies changed")
    w.export(reopened, t / "assets.zip", "assets", "all")
    files = verify(t / "assets.zip")["files"]
    need(files["License.txt"][1] == expected, "Wrong runtime licence")
    print("PASS V200 ReCreate, Qt Save As, offline installation, preview and asset licence")
    if os.name != "nt" or os.environ.get("MTB_FFMPEG_ARCHIVE"):
        pkg = t / "private.zip"
        receipt = assemble(build, pkg)
        verify_tools(pkg)
        deployed = deploy(pkg, t / "Private", receipt["sha256"])
        script = (
            "import sys; sys.path.insert(0,sys.argv[1]); "
            "from workspace100 import Workspace; from master80 import Master; "
            "b=sys.argv[1]+'/bin'; w=Workspace(b,Master(b,sys.argv[2])); "
            "from pathlib import Path; from files100 import describe; "
            "doc=Path(sys.argv[3]); pkg=Path.cwd()/'Reviewed.zip'; "
            "report=w.export(doc, pkg, 'reviewed',backend='cpu'); "
            "info=w.install(pkg,Path.cwd()/'Relocated',report['sha256']); "
            "saved=Path.cwd()/'Relocated'/info['entry']; "
            "print(w.open(saved).d['format'],describe(report).splitlines()[0])"
        )
        out = subprocess.check_output([sys.executable, "-IB", "-c", script, deployed,
                                       t / "Offline workspace", reopened], cwd=t, text=True)
        need(out.strip() == "9 Reopened the ZIP and matched 1 saved preview on CPU.",
             "Installed tools failed to reopen and match preview")
        print("PASS reviewed ZIP with installed preview worker and relocated V9")
        verify_tools(deployed)
        print("PASS installed V9 tools", receipt["sha256"])
    else:
        print("Windows package not checked. Set MTB_FFMPEG_ARCHIVE for the pinned kit.")


if __name__ == "__main__":
    inventory()
    with tempfile.TemporaryDirectory() as temp:
        invalid_kits(Path(temp))
        test(Path(sys.argv[1]).resolve(), Path(temp))
