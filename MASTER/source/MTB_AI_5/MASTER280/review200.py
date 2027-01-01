"""Read-only MASTER previews. One current take per engine from a verified V9 file."""

from pathlib import Path
import os, sys, re, math, json, hashlib, subprocess
from viewport90 import G, C, W, read
from master80 import need, routes, digest, command
from live160 import tools_at, safe, pin_source, classify, exe

W0, H0 = 256, 144
SIZE = W0 * H0 * 4
LABELS = dict(
    zip(
        routes,
        ["Character", "Shape", "Text 3D", "Stage", "Asset", "Video", "Movie", "Music"],
    )
)
EXT = [".obj", ".obj", ".obj", ".ppm", ".ppm", ".ppm", ".avi", ".wav"]


def sha(b):
    return hashlib.sha256(b).hexdigest()


def selection(project):
    groups = {}
    for a in project.d["assets"]:
        tag = classify(a)
        if not tag or not a[1].startswith("Generated/"):
            continue
        _, key, mode = tag
        folder = a[1].split("/")[1]
        m = re.fullmatch(
            r"[0-9]+-([a-z0-9]+)-(native|ai|hybrid)-([1-9][0-9]{0,18})", folder
        )
        need(m and m[1] == key and m[2] == mode, "Invalid take metadata")
        k = int(m[3])
        top = groups.get(key)
        if top and k < top[0]:
            continue
        if not top or k > top[0]:
            groups[key] = (k, mode, folder, [])
        need(groups[key][2] == folder, "Ambiguous take")
        groups[key][3].append(a[1])
    chosen = []
    for key, suffix in zip(routes, EXT):
        if key not in groups:
            continue
        k, mode, folder, items = groups[key]
        valid = sorted(p for p in items if Path(p).suffix.lower() == suffix)
        if not valid and key in ("asset", "stage"):
            valid = sorted(p for p in items if p.endswith(".obj"))
        need(valid, "No supported preview for " + key)
        item = valid[len(valid) // 2] if key == "video" else valid[0]
        chosen.append((key, mode, k, item))
    need(chosen, "This saved project has no generated takes.")
    return chosen


def raster(file):
    item = read(file)
    need(item, "Cannot decode " + file.name)
    kind, data = item
    img = G.QImage(W0, H0, G.QImage.Format_RGBA8888)
    img.fill(G.QColor("#101923"))
    painter = G.QPainter(img)
    try:
        painter.setRenderHint(G.QPainter.Antialiasing)
        if kind == "mesh":
            verts, edges = data
            projected = [(x - 0.42 * z, y + 0.23 * z) for x, y, z in verts]
            xs, ys = zip(*projected)
            span = max(max(xs) - min(xs), max(ys) - min(ys))
            need(span > 0, "Degenerate preview")
            scale = min(
                234 / max(max(xs) - min(xs), 1e-12), 128 / max(max(ys) - min(ys), 1e-12)
            )
            cx, cy = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2
            pts = [
                C.QPointF(128 + (x - cx) * scale, 72 - (y - cy) * scale)
                for x, y in projected
            ]
            painter.setPen(G.QPen(G.QColor(95, 196, 236, 115), 0.65))
            if edges:
                painter.drawLines([C.QLineF(pts[a], pts[b]) for a, b in edges])
            else:
                painter.drawPoints(G.QPolygonF(pts))
        elif kind == "image":
            frame = G.QImage.fromData(data)
            need(not frame.isNull(), "Invalid image")
            fit = frame.scaled(W0, H0, C.Qt.KeepAspectRatio, C.Qt.SmoothTransformation)
            painter.drawImage((W0 - fit.width()) // 2, (H0 - fit.height()) // 2, fit)
        elif kind == "amplitude":
            need(data, "Empty waveform")
            painter.setPen(G.QPen(G.QColor("#6bdcba"), 1.25))
            for x in range(W0):
                lo = x * len(data) // W0
                amp = max(data[lo : max(lo + 1, (x + 1) * len(data) // W0)]) * 65
                painter.drawLine(C.QLineF(x, 72 - amp, x, 72 + amp))
        else:
            raise ValueError("Unsupported preview")
    finally:
        painter.end()
    pixels = bytes(img.constBits())[:SIZE]
    need(len(pixels) == SIZE and len(set(pixels[::4])) > 1, "Empty preview")
    return pixels


def check_pixels(data, result, delta):
    # Independent integer interpolation at corners, tile boundaries and interior.
    need(len(data) == SIZE and len(result) == SIZE * 4, "Truncated preview")
    for i in range(65):
        x, y = (
            [(0, 0), (511, 0), (0, 287), (511, 287)][i]
            if i < 4
            else ((i * 131) % 512, (i * 109) % 288)
        )
        xx, yy = max(0, min(1020, 2 * x - 1)), max(0, min(572, 2 * y - 1))
        u, fx = divmod(xx, 4)
        v, fy = divmod(yy, 4)
        for ch in range(4):
            total = 0
            for j, wy in enumerate((4 - fy, fy)):
                for k, wx in enumerate((4 - fx, fx)):
                    total += (
                        data[(min(v + j, 143) * 256 + min(u + k, 255)) * 4 + ch]
                        * wx
                        * wy
                    )
            need(
                abs(result[(y * 512 + x) * 4 + ch] - (total + 8) // 16) <= delta,
                "Stale or invalid readback",
            )


def validate(info, backend, n):
    need(info["backend"] == backend and len(info["delta"]) == n, "Device mismatch")
    need(
        all(
            type(x) == int and 0 <= x <= int(backend == "radeon") for x in info["delta"]
        ),
        "Excess pixel error",
    )
    if backend == "radeon":
        need(
            info["vendor"] == 0x1002
            and info["device"] > 0
            and info["budget"] >= info["allocation"] > 0,
            "Invalid UMA hardware report",
        )
        need(
            info["samples"] == 3 * n and info["reused"] == 4 * n - 1,
            "Incomplete hardware samples",
        )
        for k in ("wall_ms", "gpu_ms"):
            a = info[k]
            need(
                len(a) == 3 and 0 < a[0] <= a[1] <= a[2] and math.isfinite(a[2]),
                "Invalid timing",
            )
    else:
        need(
            not any(
                info[k]
                for k in (
                    "samples",
                    "reused",
                    "device",
                    "vendor",
                    "allocation",
                    "budget",
                )
            ),
            "Unexpected GPU claim",
        )


def process(worker, inputs, request):
    need(1 <= len(inputs) <= 8 and all(len(b) == SIZE for b in inputs), "Invalid batch")
    pin = digest(worker)
    backend = (
        "radeon"
        if request == "radeon" or (request in ("auto", "window") and os.name == "nt")
        else "cpu"
    )
    reason = None
    while True:
        try:
            proc = subprocess.run(
                [worker, backend, str(len(inputs))],
                input=b"".join(inputs),
                capture_output=True,
                timeout=60,
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
            )
            need(proc.returncode == 0, "Preview worker code " + str(proc.returncode))
            header, sep, raw = proc.stdout.partition(b"\n")
            need(
                sep and len(header) < 4096 and len(raw) == len(inputs) * SIZE * 4,
                "Invalid output size",
            )
            info = json.loads(header)
            validate(info, backend, len(inputs))
            outputs = [raw[i : i + 4 * SIZE] for i in range(0, len(raw), 4 * SIZE)]
            for a, b, e in zip(inputs, outputs, info["delta"]):
                check_pixels(a, b, e)
            break
        except (ValueError, RuntimeError, subprocess.TimeoutExpired, KeyError) as exc:
            if backend != "radeon" or request == "radeon":
                raise
            reason = str(exc)[:120]
            backend = "cpu"
    need(digest(worker) == pin, "Preview worker changed")
    info.update(fallback=reason, worker=pin)
    return info, outputs


def window(items, images, info, *, sample=None):
    need(len(items) == len(images) and 0 < len(items) <= 8, "Wrong preview count")
    dialog = W.QDialog()
    heading = "Saved outputs"
    hint = "Latest saved take per engine. Select a preview to inspect it."
    if sample is not None:
        heading = "MCP preview"
        settings = (
            f"Size {sample['size']:g}"
            if sample["size"] is not None
            else f"Seed {sample['seed']}"
        )
        hint = settings + "    ·    Temporary output"
        if sample["changedPixels"] is not None:
            heading = "Native and Hybrid"
            total = sample["items"][0]["files"]
            hint = f"{settings}    ·    {len(sample['changedFiles'])} of {total} files differ    ·    {sample['changedPixels']:,} changed preview pixels"
    dialog.setWindowTitle("MTBStudioX Pro  |  " + heading)
    dialog.setStyleSheet("""
        QDialog, QWidget#grid, QScrollArea, QScrollArea > QWidget > QWidget {background:#0b121b}
        QLabel {color:#e5edf5;font-size:14px;background:transparent}
        QLabel#sub {color:#9db4c8;font-size:13px}
        QLabel#heading {font-size:20px;font-weight:600}
        QLabel#device {color:#8fe5d8;background:#123039;border-radius:5px;padding:6px 10px;font-weight:600}
        QScrollArea {border:0}
        QPushButton {color:#d9e8f6;background:#182737;border:1px solid #2c4154;border-radius:6px;padding:8px 14px}
        QPushButton:hover, QPushButton:focus {border:1px solid #75d5ce;background:#183640}
        QToolButton {color:#d9e8f6;font-size:14px;background:#152333;border-radius:7px;
            border:1px solid #23374a;padding:6px 6px 9px}
        QToolButton:hover, QToolButton:focus {border:1px solid #75d5ce;background:#183640}
        QScrollBar:vertical {background:#0b121b;width:10px}
        QScrollBar::handle:vertical {background:#45657c;min-height:20px;border-radius:4px}
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {height:0}
        """)
    layout = W.QVBoxLayout(dialog)
    layout.setContentsMargins(16, 14, 16, 14)
    head = W.QHBoxLayout()
    layout.addLayout(head)
    title = W.QLabel("Saved outputs")
    title.setObjectName("heading")
    head.addWidget(title)
    head.addStretch()
    device = W.QLabel(
        "890M  ·  DirectX 12" if info["backend"] == "radeon" else "CPU preview"
    )
    device.setObjectName("device")
    head.addWidget(device)
    subtitle = W.QLabel()
    subtitle.setObjectName("sub")
    subtitle.setWordWrap(True)
    layout.addWidget(subtitle)
    stack = W.QStackedWidget()
    layout.addWidget(stack)
    area = W.QScrollArea()
    area.setAlignment(C.Qt.AlignHCenter | C.Qt.AlignTop)
    stack.addWidget(area)
    grid = W.QWidget()
    grid.setObjectName("grid")
    table = W.QGridLayout(grid)
    table.setContentsMargins(0, 6, 0, 0)
    table.setSpacing(10)
    panel = W.QWidget()
    panel.setObjectName("grid")
    stack.addWidget(panel)
    detail = W.QVBoxLayout(panel)
    shown = W.QLabel()
    shown.setAlignment(C.Qt.AlignCenter)
    detail.addWidget(shown, 1)
    nav = W.QHBoxLayout()
    detail.addLayout(nav)
    back, prev, nxt = [W.QPushButton(s) for s in ("All outputs", "Previous", "Next")]
    for b in (back, prev, nxt):
        b.setAutoDefault(False)
    nav.addWidget(back)
    nav.addStretch()
    nav.addWidget(prev)
    nav.addWidget(nxt)
    pics = []
    names = []
    buttons = []
    current = 0
    rect = W.QApplication.primaryScreen().availableGeometry()
    cols = 2 if len(items) > 1 and rect.width() >= 710 else 1
    width = max(180, min(400, (rect.width() - 120) // cols))

    def focus(i):
        nonlocal current
        current = i % len(items)
        title.setText(LABELS[items[current]["engine"]])
        subtitle.setText(
            names[current] + "    /    " + str(current + 1) + " of " + str(len(items))
        )
        shown.setPixmap(
            pics[current].scaled(
                min(512, max(180, rect.width() - 110)),
                288,
                C.Qt.KeepAspectRatio,
                C.Qt.SmoothTransformation,
            )
        )
        stack.setCurrentIndex(1)
        back.setFocus()

    def overview():
        stack.setCurrentIndex(0)
        title.setText(heading)
        subtitle.setText(("Radeon unavailable. " if info["fallback"] else "") + hint)
        buttons[current].setFocus()
        area.ensureWidgetVisible(buttons[current])

    back.clicked.connect(lambda checked=False: overview())
    prev.clicked.connect(lambda checked=False: focus(current - 1))
    nxt.clicked.connect(lambda checked=False: focus(current + 1))
    prev.setEnabled(len(items) > 1)
    nxt.setEnabled(len(items) > 1)
    for i, (row, buf) in enumerate(zip(items, images)):
        pic = G.QImage(buf, 512, 288, 2048, G.QImage.Format_RGBA8888).copy()
        pics.append(G.QPixmap.fromImage(pic))
        mode = {"native": "Native", "ai": "Local AI", "hybrid": "Hybrid"}[row["mode"]]
        names.append(mode if sample is not None else f'{mode}   ·   Take {row["take"]}')
        card = W.QToolButton()
        card.setToolButtonStyle(C.Qt.ToolButtonTextUnderIcon)
        card.setIcon(G.QIcon(pics[-1]))
        card.setIconSize(C.QSize(width, width * 9 // 16))
        card.setText(LABELS[row["engine"]] + "    /    " + names[-1])
        card.setAccessibleName(card.text())
        card.setCursor(C.Qt.PointingHandCursor)
        card.clicked.connect(lambda checked=False, index=i: focus(index))
        table.addWidget(card, i // cols, i % cols)
        buttons.append(card)
    area.setWidget(grid)
    dialog.resize(
        min(cols * (width + 28) + 62, rect.width() - 32),
        min(735 if len(items) > cols else 470, rect.height() - 48),
    )
    dialog.cards = buttons
    dialog.pages = stack
    dialog.controls = (back, prev, nxt)
    dialog.caption = title
    overview()
    return dialog


def review(build, host, request, file):
    need(request in ("auto", "window", "radeon", "cpu"), "Unknown preview mode")
    app = (
        (W.QApplication.instance() or W.QApplication([]))
        if request == "window"
        else None
    )
    t = tools_at(build)
    src = safe(file)
    pr, aux, check = pin_source(t.export, src)
    command(t.reader, "strict" if pr.d["sealed"] else "open", src)
    rows, inputs = [], []
    for key, mode, take, path in selection(pr):
        data = raster(pr.root / path)
        inputs.append(data)
        rows.append(
            dict(
                engine=key,
                mode=mode,
                take=take,
                resource=pr.pins[path],
                input=sha(data),
            )
        )
    check()
    info, images = process(exe(Path(build), "mtb_preview200"), inputs, request)
    for row, image in zip(rows, images):
        row["output"] = sha(image)
    check()
    result = dict(
        document=digest(src), host=digest(Path(host)), items=rows, device=info
    )
    if app:
        dialog = window(rows, images, info)
        dialog.exec() if hasattr(dialog, "exec") else dialog.exec_()
    return result
