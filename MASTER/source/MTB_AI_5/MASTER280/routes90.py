"""Exercise the visible selectors and resource previews against one full batch."""

import os, sys, tempfile, types, time
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
sys.path.insert(0, str(Path(__file__).resolve().parent))
from live90 import Window, W, Master, need, routes

app = W.QApplication([])
with tempfile.TemporaryDirectory(prefix="Batch90-") as root:
    m = Master(sys.argv[1], Path(root) / "workspace")
    args = types.SimpleNamespace(prompt="generate all ai seed 137", source="", host="")
    w = Window(args, m)
    w.show()

    def run(label):
        w.buttons[label].click()
        timeout = time.monotonic() + 1800
        while w.job:
            need(time.monotonic() < timeout, "timeout")
            app.processEvents()
            time.sleep(0.03)
        app.processEvents()
        need(not w.status.text().startswith("Stopped"), w.status.text())

    if len(sys.argv) > 2:
        w.source.setText(str(Path(sys.argv[2]).resolve()))
        run("ReCreate")
    else:
        run("Generate new")
    need(len(w.files) == 45 and w.take.count() == 9, "Incomplete inventory")
    for r in routes:
        w.take.setCurrentText(next(t for t in m.takes() if t.split("-")[1] == r))
        need(w.route.currentText() == r, r)
        for i in range(w.resource.count()):
            w.resource.setCurrentIndex(i)
            if w.left.kind != "empty" and (
                w.left.image is None or not w.left.image.isNull()
            ):
                break
        else:
            raise ValueError("Missing preview " + r)
        need(not w.left.grab().isNull(), r)
        print(
            "PASS",
            r,
            w.resource.count(),
            w.left.kind,
            Path(w.target()).name,
            flush=True,
        )
    w.take.setCurrentText(next(t for t in m.takes() if "-asset-" in t))
    w.resource.setCurrentText("asset.mtl")
    w.prompt.setText("colour #44bb99")
    run("Preview ReEdit")
    need(w.right.data == "#44bb99" and w.go.isEnabled(), "material")
    w.buttons["Discard"].click()
    need(not w.pending and len(m.history) == 1, "discard")
    print("PASS material review and discard")
    w.close()
