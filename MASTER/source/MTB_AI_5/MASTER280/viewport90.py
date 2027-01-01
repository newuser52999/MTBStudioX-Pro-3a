"""Bounded CPU viewport. Selection indices always refer to the source OBJ rows."""

import math, struct
from pathlib import Path

try:
    from PySide6 import QtCore as C, QtGui as G, QtWidgets as W
except ModuleNotFoundError as missing:
    if missing.name != "PySide6":
        raise
    # Isolated Python skips per-user packages. Allow only Qt and its binding.
    import importlib.machinery, site, sys
    class QtLocator:
        @staticmethod
        def find_spec(fullname, path=None, target=None):
            if not path and fullname in ("PySide6", "shiboken6"):
                return importlib.machinery.PathFinder.find_spec(fullname,[site.getusersitepackages()])
    sys.meta_path.append(QtLocator)
    try:
        try:
            from PySide6 import QtCore as C, QtGui as G, QtWidgets as W
        except ModuleNotFoundError as missing_qt:
            if missing_qt.name != "PySide6":
                raise
            from PySide2 import QtCore as C, QtGui as G, QtWidgets as W
    finally:
        sys.meta_path.remove(QtLocator)
from preview80 import sample
from master80 import need


def read(path, plane="v"):
    p = Path(path)
    if p.stat().st_size > 64 << 20:
        return None
    if p.suffix.lower() == ".obj":
        points = []
        edges = []
        with p.open(encoding="utf8") as f:
            for row in f:
                t = row.split()
                if not t:
                    continue
                if t[0] == plane and plane in ("v", "vt"):
                    v = list(map(float, t[1 : 4 if plane == "v" else 3]))
                    if plane == "vt":
                        v.append(0)
                    need(
                        len(v) == 3
                        and all(math.isfinite(x) and abs(x) < 1e15 for x in v),
                        "Invalid OBJ coordinates",
                    )
                    points.append(tuple(v))
                    if len(points) > 65000:
                        return None
                elif t[0] == "f" and plane != "f" and len(edges) < 45000:
                    ids = []
                    for item in t[1:]:
                        if item.startswith("#"):
                            break
                        parts = item.split("/")
                        index = 1 if plane == "vt" else 0
                        if len(parts) <= index or not parts[index]:
                            break
                        n = int(parts[index])
                        ids.append(n - 1 if n > 0 else len(points) + n)
                    if len(ids) > 2:
                        edges.extend(zip(ids, ids[1:] + ids[:1]))
        if not points:
            return None
        return "mesh", (
            points,
            [
                (a, b)
                for a, b in edges[:45000]
                if min(a, b) >= 0 and max(a, b) < len(points)
            ],
        )
    if p.suffix.lower() == ".png":
        data = p.read_bytes()
        w, h = struct.unpack_from(">II", data, 16)
        if (
            data[:8] == b"\x89PNG\r\n\x1a\n"
            and 0 < w <= 8192
            and 0 < h <= 8192
            and w * h <= 8388608
        ):
            return "image", data
        return None
    return sample(p)


def compare(root, changes, plane):
    for name, out in sorted(
        changes.items(),
        key=lambda item: Path(item[0]).suffix not in (".obj", ".png", ".ppm"),
    ):
        try:
            a, b = read(root / name, plane), read(out, plane)
            if a and b:
                return name, a, b
        except Exception:
            continue
    return None


class View(W.QWidget):
    picked = C.Signal(list)
    rotated = C.Signal(float, float, float)

    def __init__(self):
        super().__init__()
        self.setMinimumSize(210, 190)
        self.start = None
        self.setData(None)

    def setData(self, data):
        self.kind, self.data = data or ("empty", None)
        self.points = []
        self.bounds = None
        if self.kind == "mesh":
            axes = list(zip(*self.data[0]))
            self.bounds = tuple((min(axis), max(axis)) for axis in axes)
        self.selected = set()
        self.start = None
        self.overlay = None
        self.image = G.QImage.fromData(self.data) if self.kind == "image" else None
        self.pose(0.0, 0.0, 1.0)

    def pose(self, yaw, pitch, zoom):
        self.yaw, self.pitch, self.zoom = yaw, pitch, zoom
        self.update()

    def project(self):
        pts, edges = self.data
        cy, sy = math.cos(self.yaw), math.sin(self.yaw)
        cp, sp = math.cos(self.pitch), math.sin(self.pitch)
        center = [(low + high) / 2 for low, high in self.bounds]
        x0, y0, z0 = center
        s = (
            self.zoom
            * 0.82
            * min(self.width(), self.height())
            / max(1e-8, max(high - low for low, high in self.bounds))
        )
        return [
            C.QPointF(
                self.width() / 2 + s * (cy * (x - x0) + sy * (z - z0)),
                self.height() / 2
                - s * (cp * (y - y0) - sp * (cy * (z - z0) - sy * (x - x0))),
            )
            for x, y, z in pts
        ]

    def paintEvent(self, event):
        p = G.QPainter(self)
        try:
            r = self.rectForView()
            p.fillRect(r, G.QColor("#10161f"))
            p.setPen(G.QColor("#1a2431"))
            for x in range(self.width() // 2 % 28, self.width(), 28):
                p.drawLine(x, 0, x, self.height())
            for y in range(self.height() // 2 % 28, self.height(), 28):
                p.drawLine(0, y, self.width(), y)
            p.setPen(G.QColor("#68e0c5"))
            if self.kind == "mesh":
                self.points = self.project()
                if self.data[1]:
                    p.setPen(G.QColor("#4b999c"))
                    p.drawLines(
                        [
                            C.QLineF(self.points[a], self.points[b])
                            for a, b in self.data[1]
                        ]
                    )
                p.setPen(G.QPen(G.QColor("#83e5da"), 2))
                p.drawPoints(G.QPolygonF(self.points))
                p.setPen(G.QPen(G.QColor("#ffb65b"), 5))
                for i in self.selected:
                    if 0 <= i < len(self.points):
                        p.drawPoint(self.points[i])
            elif self.kind == "colour":
                p.fillRect(r.adjusted(32, 32, -32, -32), G.QColor(self.data))
            elif self.kind == "image" and not self.image.isNull():
                size = self.image.size().scaled(r.size(), C.Qt.KeepAspectRatio)
                self.area = C.QRect(C.QPoint(), size)
                self.area.moveCenter(r.center())
                p.drawImage(self.area, self.image)
            elif self.kind == "amplitude":
                for i, v in enumerate(self.data):
                    x = int(i * self.width() / len(self.data))
                    y = int(self.height() / 2)
                    d = int(y * v)
                    p.drawLine(x, y - d, x, y + d)
            else:
                p.drawText(r, C.Qt.AlignCenter, "No visual preview")
            if self.overlay is not None:
                p.fillRect(self.overlay, G.QColor(75, 215, 176, 50))
                p.setPen(G.QColor("#ffb65b"))
                p.drawRect(self.overlay)
        finally:
            p.end()

    def rectForView(self):
        return C.QRect(0, 0, self.width(), self.height())

    def wheelEvent(self, e):
        self.pose(
            self.yaw,
            self.pitch,
            min(
                6.0,
                max(
                    0.25,
                    self.zoom * 1.15 ** max(-12, min(12, e.angleDelta().y() / 120)),
                ),
            ),
        )
        self.rotated.emit(self.yaw, self.pitch, self.zoom)

    def mousePressEvent(self, e):
        self.start = e.pos()
        self.mask = bool(e.modifiers() & C.Qt.ShiftModifier) or self.kind == "image"

    def mouseMoveEvent(self, e):
        if self.start is None:
            return
        if self.mask:
            self.overlay = C.QRect(self.start, e.pos()).normalized()
            self.update()
        elif self.kind == "mesh":
            d = e.pos() - self.start
            self.start = e.pos()
            self.pose(self.yaw + d.x() * 0.012, self.pitch + d.y() * 0.012, self.zoom)
            self.rotated.emit(self.yaw, self.pitch, self.zoom)

    def mouseReleaseEvent(self, e):
        if self.start is None:
            return
        self.mouseMoveEvent(e)
        self.start = None
        if not self.mask:
            return
        if self.kind == "mesh":
            self.selected = {
                i
                for i, q in enumerate(self.points)
                if self.overlay.contains(q.toPoint())
            }
            self.picked.emit(sorted(self.selected))
            self.overlay = None
        elif self.kind == "image" and not self.image.isNull():
            rect = self.overlay.intersected(self.area)
            if rect.isEmpty():
                self.picked.emit([])
            else:
                sx = self.image.width() / self.area.width()
                sy = self.image.height() / self.area.height()
                x = int((rect.x() - self.area.x()) * sx)
                y = int((rect.y() - self.area.y()) * sy)
                self.picked.emit(
                    [
                        x,
                        y,
                        min(self.image.width() - x, max(1, int(rect.width() * sx))),
                        min(self.image.height() - y, max(1, int(rect.height() * sy))),
                    ]
                )
        self.update()
