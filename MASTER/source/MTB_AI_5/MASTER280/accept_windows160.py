"""Checks V101..V160 against the built host and private temporary projects."""

from pathlib import Path
import argparse, hashlib, json, os, shutil, sys, tempfile, time, types, zipfile
from unittest.mock import patch

BASE = Path(__file__).resolve().parent
sys.path.insert(0, str(BASE))
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
from master80 import Master, command, need, routes, modes
from windows_host import exe
from workspace100 import Workspace, sha, signature, verify
from package_io import fresh
from live160 import previous
from master120 import extend


def check(i, label, ok):
    need(ok and i not in passed, f"V{i} failed {label}")
    passed.add(i)
    print(f"V{i} PASS {label}", flush=True)


def refused(fn, match=""):
    try:
        fn()
    except (ValueError, RuntimeError, OSError, KeyError) as e:
        if match and match.lower() not in str(e).lower():
            raise
        return True
    raise AssertionError("Expected refusal")


def stamp(folder):
    return {
        p.relative_to(folder).as_posix(): sha(p)
        for p in folder.rglob("*")
        if p.is_file()
    }


def workspace(t, attached=True):
    m = Master(build, t / "Studio")
    m.attached = host if attached else None
    return Workspace(build, m)


def generate(t, code):
    folder = t / "Session Å"
    report = json.loads(command(host, "--master160", str(code), folder))
    doc = folder / "Project.mtbx"
    need(report["document"] == sha(doc), "Unexpected host result")
    return doc, report


def engines(root, i):
    mode = modes[i]
    t = root / ("batch-" + mode)
    t.mkdir()
    w = workspace(t)
    doc, report = generate(t, 48208 + 9 * i)
    need(report["mode"] == mode and report["engine"] == "all", "Wrong mode")
    project = w.open(doc)
    expected = signature(project)
    label = w.checkpoint(doc)
    doc.parent.rename(t / "Disconnected")
    recovered, point, skips = w.restore(doc, t / "Recovered")
    need(
        point == label and not skips and signature(w.open(recovered)) == expected,
        "Offline recovery",
    )
    copied = w.portable(recovered, t / "Portable")
    need("routes=8" in command(w.m.reader, "strict", copied), "Route lost on V9 copy")
    for j, key in enumerate(routes):
        dest = t / (key + ".zip")
        w.export(copied, dest, "assets", key)
        group = f"-{key}-{mode}-"
        files = {
            "Data/Assets/" + k: v
            for k, v in project.pins.items()
            if k.startswith("Generated/") and group in k.split("/")[1]
        }
        actual = {
            k: v[1]
            for k, v in verify(dest)["files"].items()
            if k.startswith("Data/Assets/Generated/")
        }
        r = report["results"][key]
        check(
            101 + i * 8 + j,
            mode + " " + key + " offline checkpoint, V160 copy and asset bytes",
            files == actual
            and len(actual) == r["files"]
            and len(actual) > 0
            and (r["learned"] == 0 if i == 0 else r["learned"] > 0 or r["fallback"]),
        )
    need(
        stamp(t / "Disconnected") == {k: v for k, v in project.pins.items()}
        or all(sha(t / "Disconnected" / k) == v for k, v in project.pins.items()),
        "Changed saved files",
    )


def main():
    global build, host, passed
    p = argparse.ArgumentParser()
    p.add_argument("build", type=Path)
    p.add_argument("--host", type=Path)
    p.add_argument("--section", choices=[*modes, "workflows", "all"], default="all")
    p.add_argument("--preview", type=Path)
    a = p.parse_args()
    build = a.build.resolve()
    host = (
        a.host.resolve(strict=True) if a.host else exe(build / "host", "mtbstudiox_pro")
    )
    passed = set()
    expected = set()
    with tempfile.TemporaryDirectory(prefix="MTB160-") as td:
        t = Path(td)
        for i, mode in enumerate(modes):
            if a.section in ("all", mode):
                engines(t, i)
                expected.update(range(101 + 8 * i, 109 + 8 * i))
        if a.section in ("all", "workflows"):
            workflows(t, a.preview)
            expected.update(range(125, 161))
    need(passed == expected, "Missing integration case")


def workflows(t, preview):
    w = workspace(t)
    m = w.m
    doc, report = generate(t, 48201)
    for key in ("Notices.txt", "License.txt", doc.name + ".editor.json"):
        (doc.parent / key).write_bytes(b'{"test":1}')
    (doc.parent / "learning.jsonl").write_bytes(b"private-only")
    (doc.parent / "weights").mkdir()
    (doc.parent / "weights/bank").write_bytes(b"fixture")
    before = stamp(doc.parent)
    copy = w.portable(doc, t / "Français 雪")
    check(
        125,
        "Attached portable V9 copy with Unicode name",
        copy.name == "Project.mtbx"
        and signature(w.open(copy)) == signature(w.open(doc)),
    )
    check(
        126,
        "Editor settings and both notices retained",
        all(
            sha(copy.parent / k) == before[k]
            for k in ("Notices.txt", "License.txt", doc.name + ".editor.json")
        ),
    )
    check(
        127,
        "Unregistered profile files excluded",
        not (copy.parent / "weights").exists()
        and not (copy.parent / "learning.jsonl").exists(),
    )
    refused_target = t / "existing"
    refused_target.mkdir()
    check(
        128,
        "Preserve an existing empty destination",
        refused(lambda: w.portable(doc, refused_target))
        and not list(refused_target.iterdir()),
    )
    check(
        129,
        "Protected folders stay read-only",
        all(
            refused(lambda: w.portable(doc, t / k / "Out"), "Protected")
            for k in ("AI", "Learning", "weights", "VerifiedWeights", ".git")
        ),
    )
    check(
        130,
        "No workspace or source recursion",
        all(
            refused(lambda: w.portable(doc, k / "Out"), "overlaps")
            for k in (w.root, doc.parent)
        ),
    )
    local = Master(build, t / "Other")
    off = Workspace(build, local).portable(doc, t / "Detached")
    check(
        131,
        "Direct companion and host produce identical files",
        stamp(copy.parent) == stamp(off.parent),
    )
    old = m.attached
    m.attached = t / "Dummy" / host.name
    m.attached.parent.mkdir()
    m.attached.write_bytes(b"never started")
    worker = m.attached.parent / "Master80" / m.s.gen.name
    worker.parent.mkdir()
    worker.write_bytes(b"different")
    check(
        132,
        "Mismatched attached generator refused",
        refused(lambda: w.portable(doc, t / "BadWorker"), "Worker mismatch")
        and not (t / "BadWorker").exists(),
    )
    m.attached = old
    with patch(
        "workspace100.command",
        return_value='{"mode":"copy","engine":"save","document":"bad"}',
    ):
        check(
            133,
            "Missing document aborts receipt validation",
            refused(lambda: w.portable(doc, t / "NoOutput"))
            and not (t / "NoOutput").exists(),
        )
    import workspace100 as api

    real = api.command

    def bad_receipt(*args):
        r = json.loads(real(*args))
        r["document"] = "0" * 64
        return json.dumps(r)

    with patch("workspace100.command", side_effect=bad_receipt):
        check(
            134,
            "Corrupted host receipt rejected",
            refused(lambda: w.portable(doc, t / "Corrupt"), "receipt mismatch")
            and not (t / "Corrupt").exists(),
        )

    def changed(*args):
        r = real(*args)
        (doc.parent / "License.txt").write_bytes(b"changed")
        return r

    with patch("workspace100.command", side_effect=changed):
        check(
            135,
            "Changed licence stops publication",
            refused(lambda: w.portable(doc, t / "Stale"), "changed source")
            and not (t / "Stale").exists(),
        )
    (doc.parent / "License.txt").write_bytes(b'{"test":1}')
    check(136, "Private staging folders removed", not list(t.rglob(".mtb-out-*")))
    base = w.checkpoint(doc)
    check(
        137,
        "Repeat portable checkpoint deduplicated",
        w.checkpoint(doc) == base and len(w.revisions(doc)) == 1,
    )
    (doc.parent / "License.txt").write_bytes(b"next")
    second = w.checkpoint(doc)
    check(
        138,
        "Licence-only edit creates a recovery point",
        second != base and len(w.revisions(doc)) == 2,
    )
    (w._store(doc) / (second + ".json")).write_text('{"data":[]}')
    restored, pin, skips = w.restore(doc, t / "Fallback")
    check(
        139,
        "Invalid recovery metadata falls back to last good revision",
        pin == base
        and skips[0][0] == second
        and sha(restored.parent / "License.txt") == before["License.txt"],
    )
    check(
        140,
        "Invalid explicit recovery remains unpublished",
        refused(lambda: w.restore(doc, t / "Missing", second))
        and not (t / "Missing").exists(),
    )
    (doc.parent / "License.txt").write_bytes(b'{"test":1}')
    from live90 import Window
    from viewport90 import W

    app = W.QApplication.instance() or W.QApplication([])
    args = types.SimpleNamespace(
        build=build, source=str(copy), host=str(host), prompt="", config="Release"
    )
    gui = Window(args, m)
    gui.show()
    gui.buttons["Project files"].click()
    app.processEvents()
    d = gui.files_window

    def execute(op, dst=None):
        d.action.setCurrentIndex(op)
        if dst is not None:
            d.dest.setText(str(dst))
        d.go.click()
        deadline = time.monotonic() + 600
        while d.job is not None:
            app.processEvents()
            time.sleep(0.01)
            need(time.monotonic() < deadline, "Qt wait exceeded")
        need(d.last is not None, d.details.toPlainText())
        return d.last

    check(
        141,
        "V160 host passed to the project dialog",
        d.isModal()
        and d.isVisible()
        and d.ws.m.attached == host
        and d.action.itemText(11) == "Save portable V9 copy",
    )
    q = execute(11, t / "Qt portable")
    check(
        142,
        "Portable action completes through attached window",
        q.is_file() and signature(w.open(q)) == signature(w.open(copy)),
    )
    if preview:
        need(d.grab().save(str(preview)), "Preview")
    first = execute(2)
    check(
        143,
        "Qt reopen activates an immutable Studio revision",
        first == m.verify() and d.source.text() == str(m.state),
    )
    current = stamp(first)
    state = w.open(m.state)
    q = execute(11, t / "Qt revision")
    check(
        144,
        "Detached working copy has no history receipt",
        not (q.parent / "MTB_RECORE_SHA256").exists()
        and signature(w.open(q)) == signature(state),
    )
    saved = execute(0)
    check(
        145, "Current revision checkpoint is reusable", w.checkpoint(m.state) == saved
    )
    z = t / "Take.zip"
    receipt = execute(4, z)
    check(
        146,
        "Qt editable archive verified",
        receipt["reopened"] and receipt["sha256"] == sha(z),
    )
    d.source.setText(str(z))
    verified = execute(9)
    check(
        147,
        "GUI verifies the saved archive independently",
        verified == ("editable", len(verify(z)["files"])),
    )
    dest = t / "Install"
    check(
        148,
        "GUI install verifies the relocated V9 project",
        execute(10, dest) == "editable"
        and signature(w.open(dest / "Project/Project.mtb")) == signature(state),
    )
    d.current.click()
    d.auto.setChecked(True)
    d.source.setText(str(q))
    check(
        149,
        "Switching projects clears the checkpoint timer",
        not d.auto.isChecked() and not d.clock.isActive(),
    )
    d.reject()
    gui.close()
    app.processEvents()
    check(
        150,
        "GUI operations preserve the sealed take",
        current == stamp(first) and m.verify() == first,
    )
    stale = Workspace(build, Master(build, m.folder))
    more = extend(m, mode="hybrid", route="asset", seed=162)
    check(
        151,
        "Add take uses the pinned V160 generator",
        len(m.takes()) == 2 and m.verify() == more,
    )
    check(
        152,
        "Outdated Studio cursor blocks portable output",
        refused(lambda: stale.portable(m.state, t / "Old"), "Workspace changed")
        and not (t / "Old").exists(),
    )
    appended = w.portable(m.state, t / "Appended")
    check(
        153,
        "Both takes survive detached reopen",
        previous(w.open(appended)) == 2
        and "routes=2" in command(m.reader, "strict", appended),
    )
    check(
        154,
        "Undo preserves the earlier take",
        m.move(-1) == first and stamp(first) == current,
    )
    check(
        155,
        "Redo restores the new take and checkpoint",
        m.move(1) == more
        and previous(w.open(m.state)) == 2
        and w.checkpoint(m.state) != saved,
    )
    recovered, label, errors = w.restore(m.state, t / "Old take", saved)
    check(
        156,
        "Recover selected earlier take without moving cursor",
        previous(w.open(recovered)) == 1
        and label == saved
        and not errors
        and m.verify() == more,
    )
    pack = t / "Both.zip"
    output = w.export(appended, pack, "editable")
    check(
        157,
        "Archive pin rejects subsequent replacement",
        refused(lambda: w.install(pack, t / "Refused", "0" * 64))
        and not (t / "Refused").exists(),
    )
    appended.parent.rename(t / "Moved")
    info = w.install(pack, t / "Independent", output["sha256"])
    relocated = t / "Independent" / info["entry"]
    check(
        158,
        "Relocated project opens offline with both takes",
        previous(w.open(relocated)) == 2,
    )
    restart = Workspace(build, Master(build, m.folder))
    check(
        159,
        "Fresh Studio session verifies the saved revisions",
        restart.m.verify() == more
        and len(restart.m.history) == 2
        and restart.revisions(m.state)[-1] == saved,
    )
    check(
        160,
        "Original assets, learning fixture, weight fixture and history unchanged",
        stamp(doc.parent) == before
        and stamp(first) == current
        and not list(t.rglob(".mtb-out-*")),
    )


if __name__ == "__main__":
    main()
