"""Ninety cumulative checks using real Qt controls and compiled Studio tools."""

import os, sys, tempfile, time, types, zipfile, json
from pathlib import Path

base = Path(__file__).resolve().parent
sys.path.insert(0, str(base))
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
from live90 import Window, W, G, C, Master, parse, spaces, routes, read, need
from master80 import digest, contents, command
from operations import transform


def mouse(view, kind, button, modifier, point):
    event = G.QMouseEvent(
        kind,
        C.QPointF(point),
        button,
        button if kind == C.QEvent.MouseButtonPress else C.Qt.NoButton,
        modifier,
    )
    W.QApplication.sendEvent(view, event)
    app.processEvents()


app = W.QApplication([])
app.setStyle("Fusion")
build = Path(sys.argv[1]).resolve()
config = sys.argv[2] if len(sys.argv) > 2 else "Release"


def refused(fn):
    try:
        fn()
    except (ValueError, RuntimeError):
        return True
    return False


def test(root):
    m = Master(build, root / "work", config)
    args = types.SimpleNamespace(
        source="", prompt="generate shape hybrid seed 81", host=""
    )
    w = Window(args, m)
    w.show()
    app.processEvents()
    count = 0

    def check(n, title, ok):
        nonlocal count
        need(n == count + 1 and ok, f"V{n} {title} failed. {w.status.text()}")
        count = n
        print(f"V{n:02} PASS {title}", flush=True)

    def wait():
        deadline = time.monotonic() + 1200
        while w.job:
            need(time.monotonic() < deadline, "timeout")
            app.processEvents()
            time.sleep(0.02)
        app.processEvents()
        need(not w.status.text().startswith("Stopped"), w.status.text())

    def click(name):
        need(w.buttons[name].isEnabled(), name + " disabled")
        w.buttons[name].click()
        wait()

    def plan(s, **k):
        return parse(s, "shape", "native", 42, 0.5, **k)[1]

    check(1, "Window shown", w.isVisible())
    check(2, "V80 workspace", m.state.name == "Studio80.json")
    check(3, "Read-only startup", not m.state.exists())
    check(4, "Missing host disabled", not w.buttons["Open in MASTER"].isEnabled())
    check(5, "Single prompt entry from launcher", w.prompt.text() == args.prompt)
    check(
        6,
        "Project picker registered",
        w.acceptDrops() and w.buttons["Browse"].isEnabled(),
    )
    check(7, "ReCreate enabled", w.buttons["ReCreate"].isEnabled())
    check(
        8, "Edit disabled on empty history", not w.buttons["Preview ReEdit"].isEnabled()
    )
    check(9, "Unapproved apply disabled", not w.go.isEnabled())
    check(
        10, "No Clone command added", not any("clone" in k.lower() for k in w.buttons)
    )
    check(11, "Prompt limited", w.prompt.maxLength() == 512)
    check(12, "No approval via input", refused(lambda: plan("apply;delete")))
    check(13, "Prompt length enforced", refused(lambda: plan("a" * 513)))
    check(14, "Path injection refused", refused(lambda: plan("../file")))
    check(
        15,
        "Brief preserved",
        plan("generate asset ai low soft calm rock")["prompt"] == "low soft calm rock",
    )
    check(16, "Mixed case", plan("CREATE STAGE")["route"] == "stage")
    check(17, "Explicit seed", plan("generate shape seed 999")["seed"] == 999)
    check(
        18,
        "Unsigned overflow",
        refused(lambda: plan("generate shape seed 18446744073709551616")),
    )
    check(19, "Character proportion", plan("generate character")["size"] == 0.5)
    check(20, "Missing take blocked", refused(lambda: plan("refine shape")))
    for i, mode in enumerate(["native", "ai", "hybrid"], 21):
        check(i, "Route " + mode, plan("generate shape " + mode)["mode"] == mode)
    check(
        24,
        "Unsupported provider rejected",
        refused(lambda: parse("", "shape", "online", 7, 0.5)),
    )
    check(25, "No remote toggle", w.mode.count() == 3)
    for i, route in enumerate(routes, 26):
        w.route.setCurrentText(route)
        check(
            i,
            "Generator selector " + route,
            parse("", w.route.currentText(), "ai", 1, 0.4)[1]["route"] == route,
        )
    check(34, "Batch mode", plan("generate all hybrid")["route"] == "all")
    w.buttons["Generate new"].click()
    check(35, "Busy guard", w.job and not w.isEnabled() and not w.close())
    wait()
    saved = m.entry()[0]
    original = contents(saved)
    check(
        36,
        "Hybrid GUI job",
        len(original) == 3
        and m.history[0]["operation"]["results"]["shape"]["learned"] > 0,
    )
    source = root / "Source"
    command(m.s.gen, source, "native", "shape", "--windows")
    doc = source / "Project.mtbx"
    before = digest(doc)
    mime = C.QMimeData()
    mime.setUrls([C.QUrl.fromLocalFile(str(doc))])
    event = G.QDropEvent(
        C.QPointF(20, 30), C.Qt.CopyAction, mime, C.Qt.LeftButton, C.Qt.NoModifier
    )
    w.dropEvent(event)
    check(
        37, "Windows project drop", event.isAccepted() and Path(w.source.text()) == doc
    )
    mime.setUrls([C.QUrl.fromLocalFile(str(doc))] * 2)
    check(38, "Ambiguous drop refused", not w.drop_path(event))
    click("ReCreate")
    base_dir = m.entry()[0]
    target = w.target()
    check(39, "ReCreate independent folder", base_dir != saved and base_dir != source)
    check(40, "Windows document unchanged", before == digest(doc))
    check(41, "Mesh loaded", w.left.kind == "mesh" and len(w.left.points) > 50)
    check(42, "Topology displayed", len(w.left.data[1]) > 0)
    a = w.left.grab().toImage()
    mouse(
        w.left,
        C.QEvent.MouseButtonPress,
        C.Qt.LeftButton,
        C.Qt.NoModifier,
        C.QPoint(60, 60),
    )
    mouse(
        w.left,
        C.QEvent.MouseButtonRelease,
        C.Qt.LeftButton,
        C.Qt.NoModifier,
        C.QPoint(120, 80),
    )
    check(43, "Drag rotation", w.left.yaw != 0 and w.left.grab().toImage() != a)
    check(44, "Camera linked", w.left.yaw == w.right.yaw)
    png = root / "texture.png"
    im = G.QImage(32, 32, G.QImage.Format_RGB888)
    im.fill(G.QColor("#aaaaaa"))
    im.save(str(png))
    check(45, "Texture decoded", G.QImage.fromData(read(png)[1]).width() == 32)
    mouse(
        w.left,
        C.QEvent.MouseButtonPress,
        C.Qt.LeftButton,
        C.Qt.ShiftModifier,
        C.QPoint(1, 1),
    )
    mouse(
        w.left,
        C.QEvent.MouseButtonRelease,
        C.Qt.LeftButton,
        C.Qt.ShiftModifier,
        C.QPoint(w.left.width() - 2, w.left.height() - 2),
    )
    check(46, "Drag mask", len(w.left.selected) > 5)
    check(
        47,
        "Mask mirrors index field",
        len(w.ids.text().split(",")) == len(w.left.selected),
    )
    w.advanced.setChecked(True)
    w.plane.setCurrentIndex(1)
    app.processEvents()
    check(48, "Switch clears vertex IDs", not w.ids.text())
    check(49, "UV space projected", w.left.kind == "mesh" and w.left.points)
    check(
        50,
        "Wrong selection plane rejected",
        refused(lambda: plan("uv 1 0", target=target, selection=[0])),
    )

    def change(cmd, name, data, sel, plane="v"):
        q = plan(cmd, target=name, selection=sel, plane=plane)
        return transform(name, data, q["op"], q["select"], q["value"])

    check(
        51,
        "Scale one vertex",
        change(
            "make the selection 100 percent larger", "a.obj", b"v 1 2 3\nv 0 0 0\n", [0]
        )
        == b"v 2 4 6\nv 0 0 0\n",
    )
    check(
        52,
        "Shift UV",
        change("uv 0.5 0", "a.obj", b"vt 0 0\n", [0], "vt") == b"vt 0.5 0\n",
    )
    check(
        53,
        "Material colour",
        change("colour #00ff00", "a.mtl", b"Kd 0 0 0\n", []) == b"Kd 0 1 0\n",
    )
    out = G.QImage.fromData(
        change("paint #ff0000", "a.png", png.read_bytes(), [1, 1, 4, 4])
    )
    check(
        54,
        "Masked paint",
        out.pixelColor(1, 1).name() == "#ff0000"
        and out.pixelColor(0, 0).name() == "#aaaaaa",
    )
    check(
        55,
        "Face winding",
        change("flip", "a.obj", b"f 1 2 3\n", [0], "f") == b"f 3 2 1\n",
    )
    w.plane.setCurrentIndex(0)
    w.ids.setText("0")
    w.prompt.setText("move selection right by 0.15")
    click("Preview ReEdit")
    check(
        56,
        "Paired previews",
        w.right.isVisible()
        and w.left.data != w.right.data
        and w.left.bounds == w.right.bounds,
    )
    check(57, "Preview immutable", m.entry()[0] == base_dir and not w.go.isHidden())
    check(58, "Affected paths listed", target in w.detail.toPlainText())
    w.prompt.setText("move selection 0.25 0 0")
    check(59, "Changing prompt invalidates", not w.pending and not w.go.isEnabled())
    click("Preview ReEdit")
    click("Apply preview")
    edited = m.entry()[0]
    check(
        60,
        "Component publication",
        edited != base_dir and digest(edited / target) != digest(base_dir / target),
    )
    take = w.take.currentText()
    check(
        61,
        "Refinement bound to take",
        plan("refine shape ai seed 22", take=take)["take"] == take,
    )
    check(
        62,
        "Different generator refused",
        refused(lambda: plan("refine movie", take=take)),
    )
    w.prompt.setText("regenerate shape ai seed 84")
    click("Preview ReEdit")
    check(
        63,
        "Local AI ran",
        "learned" in w.detail.toPlainText()
        and w.pending[0]["mode"] == w.mode.currentText() == "ai"
        and w.seed.text() == "84",
    )
    if os.environ.get("STUDIO_CAPTURE"):
        w.grab().save(os.environ["STUDIO_CAPTURE"])
    check(
        64,
        "Before and after differ",
        w.left.data != w.right.data and w.left.bounds == w.right.bounds,
    )
    click("Apply preview")
    new = m.entry()[0]
    check(65, "Group changed", new != edited and contents(new) != contents(edited))
    click("Undo")
    check(66, "Undo to component edit", m.entry()[0] == edited)
    click("Redo")
    check(67, "Redo to AI take", m.entry()[0] == new)
    check(68, "History counter", w.history.text() == "Revision 4 / 4")
    check(69, "Redo disabled at head", not w.buttons["Redo"].isEnabled())
    check(70, "First take byte identical", original == contents(saved))
    click("Verify")
    check(
        71,
        "Reopen verification",
        m.entry()[0] == new and "Completed" in w.status.text(),
    )
    resumed = Master(build, m.folder, config)
    check(72, "Resume session", resumed.cursor == 3 and resumed.entry() == m.entry())
    archive = root / "delivery.zip"
    w.run(lambda: m.export(archive))
    wait()
    check(73, "ZIP integrity", zipfile.ZipFile(archive).testzip() is None)
    with zipfile.ZipFile(archive) as z:
        z.extractall(root / "restore")
    check(
        74,
        "V9 archive",
        (root / "restore/Project.mtb").read_bytes().startswith(b"MTBHYBRID 9"),
    )
    check(75, "Workspace export blocked", refused(lambda: m.export(m.folder / "x.zip")))
    giant = root / "big.obj"
    with giant.open("wb") as f:
        f.truncate((64 << 20) + 1)
    check(76, "Preview file limit", read(giant) is None)
    bad = root / "nan.obj"
    bad.write_bytes(b"v nan 2 3\n")
    check(77, "Reject nonfinite vertices", refused(lambda: read(bad)))
    check(
        78,
        "PCM gain selection",
        plan("gain 0.8", target="a.wav", selection=[0, 20])["value"] == 0.8,
    )
    check(79, "No GPU required for drawing", w.left.grab().width() > 100)
    check(
        80,
        "Protected profile guard",
        refused(lambda: Master(build, root / "weights", config)),
    )
    w.space.setCurrentIndex(1)
    for n, (name, r) in enumerate(spaces.items(), 81):
        w.space.setCurrentText(name)
        check(n, name + " route", w.route.currentText() == r)
    w.advanced.setChecked(False)
    check(86, "Beginner hides indices", w.ids.isHidden())
    proof = json.loads((base / "Evidence/preservation.json").read_bytes())
    for n, k in enumerate(["clone", "weights", "learningSnapshot"], 87):
        parent = (
            base / "Source/integrations/Studio" if k == "clone" else base / "Source"
        )
        check(
            n,
            k + " hashes",
            proof[k] and all(digest(parent / p) == h for p, h in proof[k].items()),
        )
    check(
        90,
        "Clean close and source intact",
        w.close() and digest(doc) == before and not w.job,
    )


with tempfile.TemporaryDirectory(prefix="Studio90-") as t:
    test(Path(t))
