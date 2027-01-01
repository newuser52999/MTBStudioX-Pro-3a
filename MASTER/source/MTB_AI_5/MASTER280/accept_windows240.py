"""Windows V240 project-file transfer regressions in isolated folders."""

import argparse, json, os, sys, tempfile, time
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
from master80 import Master, command, routes, modes, need
from workspace100 import Workspace, signature, sha, verify
from windows_host import exe
from accept_windows160 import refused, stamp
from review200 import selection


def check(n, label, ok):
    need(ok and n not in seen, f"V{n} failed {label}")
    seen.add(n)
    print(f"V{n} PASS {label}", flush=True)


def start(t, code):
    m = Master(build, t / "Studio")
    m.attached = host
    w = Workspace(build, m)
    source = t / "Original π"
    r = json.loads(command(host, "--master160", str(code), source))
    file = source / "Project.mtbx"
    need(r["document"] == sha(file), "Generator receipt mismatch")
    return w, file


def batch(t, i):
    w, doc = start(t, 48208 + 9 * i)
    mode = modes[i]
    (doc.parent / "License.txt").write_text("Local licence\n")
    (doc.parent / "private.jsonl").write_text("excluded\n")
    p = w.open(doc)
    src = stamp(doc.parent)
    first = selection(p)
    archive = t / "Portable 日本.zip"
    exported = w.transfer(doc, archive, "editable", backend)
    doc.parent.rename(t / "Disconnected")
    restored = w.transfer(archive, t / "Recovered", "restore", backend)
    archive.rename(t / "Removed.zip")
    copy = Path(restored["path"])
    q = w.open(copy)
    need(
        p.pins == q.pins
        and signature(p) == signature(q)
        and len(first) == 8
        and exported["items"] == restored["items"]
        and stamp(t / "Disconnected") == src
        and not (copy.parent / "private.jsonl").exists(),
        "Restored state changed",
    )
    label = w.checkpoint(copy)
    file, saved, skips = w.restore(copy, t / "History")
    old = w.open(file)
    need(
        saved == label and not skips and signature(old) == signature(q),
        "Recovery failure",
    )
    for j, engine in enumerate(routes):
        k, method, take, path = first[j]
        item = restored["items"][j]
        check(
            201 + 8 * i + j,
            mode + " " + engine + " archived, restored offline and checkpointed",
            engine == item["engine"] == k
            and item["mode"] == mode == method
            and item["take"] == take
            and old.pins[path] == src[path] == item["resource"],
        )
    if i == 2:
        for j, engine in enumerate(routes):
            out = t / (engine + ".zip")
            receipt = w.transfer(file, out, engine, backend)
            group = {
                k: v
                for k, v in old.pins.items()
                if k.startswith("Generated/") and "-" + engine + "-hybrid-" in k
            }
            got = {
                k[12:]: v[1]
                for k, v in verify(out)["files"].items()
                if k.startswith("Data/Assets/Generated/")
            }
            check(
                225 + j,
                engine + " selective transfer from recovered V9",
                got == group
                and bool(group)
                and receipt["items"] == [restored["items"][j]],
            )


def gui(t):
    w, doc = start(t, 48201)
    archive = t / "Editable.zip"
    w.export(doc, archive, "editable")
    original = sha(archive)
    w.m.attached = None
    local = w.transfer(archive, t / "Local", "restore", backend)
    w.m.attached = host
    check(
        233,
        "Standalone restoration of V200 editable ZIP",
        sha(Path(local["path"])) == sha(doc),
    )
    bad = t / "broken.zip"
    bad.write_bytes(archive.read_bytes()[:-40])
    out = t / "Bad"
    check(
        234,
        "Truncated ZIP leaves no project",
        refused(lambda: w.transfer(bad, out, "restore", backend)) and not out.exists(),
    )
    out.mkdir()
    check(
        235,
        "Existing folder protected",
        refused(lambda: w.transfer(archive, out, "restore", backend))
        and not list(out.iterdir()),
    )
    wrong = t / "assets.zip"
    w.export(doc, wrong, "assets", "shape")
    check(
        236,
        "Runtime bundle cannot replace editable project",
        refused(lambda: w.transfer(wrong, t / "Wrong", "restore", backend))
        and not (t / "Wrong").exists(),
    )

    def stale(*args):
        row = json.loads(command(*args))
        row["document"] = "f" * 64
        return json.dumps(row)

    with patch("workspace100.command", side_effect=stale):
        check(
            237,
            "Stale host receipt rolls back staging",
            refused(
                lambda: w.transfer(archive, t / "Stale", "restore", backend),
                "receipt mismatch",
            )
            and not (t / "Stale").exists(),
        )
    from live90 import Window, W

    app = W.QApplication.instance() or W.QApplication([])
    win = Window(
        SimpleNamespace(
            build=build,
            source=str(archive),
            host=str(host),
            prompt="",
            config="Release",
        ),
        w.m,
    )
    win.show()
    win.buttons["Project files"].click()
    app.processEvents()
    d = win.files_window

    def operate(op, source, dest):
        d.source.setText(str(source))
        d.action.setCurrentIndex(op)
        if op == 14:
            d.choice.setCurrentText("shape")
        d.dest.setText(str(dest))
        d.go.click()
        deadline = time.monotonic() + 600
        while d.job is not None:
            app.processEvents()
            time.sleep(0.01)
            need(time.monotonic() < deadline, "Dialog timeout")
        need(d.last is not None, d.details.toPlainText())
        if backend == "radeon":
            need(
                d.last["device"]["backend"] == "radeon"
                and d.last["device"]["fallback"] is None,
                "Unexpected CPU preview",
            )
        return d.last

    restored = operate(13, archive, t / "UI")
    file = Path(restored["path"])
    check(
        238,
        "Qt restores editable ZIP to a new V9 folder",
        restored["items"] == local["items"] and sha(file) == sha(doc),
    )
    bundle = t / "UI.zip"
    r = operate(14, file, bundle)
    check(
        239,
        "Qt exports one checked engine",
        r["action"] == "shape"
        and r["archive"] == sha(bundle)
        and r["items"] == restored["items"],
    )
    d.close()
    win.close()
    app.processEvents()
    archive.rename(t / "Disconnected.zip")
    w.reopen(file)
    check(
        240,
        "Offline Studio revision reopens independently",
        signature(w.open(w.m.state)) == signature(w.open(doc))
        and sha(t / "Disconnected.zip") == original
        and not list(t.glob(".mtb-out-*")),
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("build", type=Path)
    p.add_argument("--host", type=Path)
    p.add_argument("--backend", choices=["cpu", "radeon"], default="cpu")
    p.add_argument("--section", choices=[*modes, "gui", "all"], default="all")
    a = p.parse_args()
    build = a.build.resolve()
    host = a.host.resolve() if a.host else exe(build / "host", "mtbstudiox_pro")
    backend = a.backend
    seen = set()
    expected = set()
    for i, mode in enumerate(modes):
        if a.section in (mode, "all"):
            with tempfile.TemporaryDirectory() as td:
                batch(Path(td), i)
            expected.update(range(201 + 8 * i, 209 + 8 * i + (8 if i == 2 else 0)))
    if a.section in ("gui", "all"):
        with tempfile.TemporaryDirectory() as td:
            gui(Path(td))
        expected.update(range(233, 241))
    need(seen == expected, "Missing V240 checks")
