"""Small read-only previews for generated project resources."""

import math, struct, wave
from pathlib import Path


def sample(path):
    p = Path(path)
    if p.stat().st_size > 64 << 20:
        return
    ext = p.suffix.lower()
    if ext == ".obj":
        pts = []
        with p.open(encoding="utf8") as f:
            for row in f:
                if row.startswith("v "):
                    x, y, z = map(float, row.split()[1:4])
                    pts.append((x - 0.45 * z, y + 0.22 * z))
                    if len(pts) >= 65000:
                        break
        if not pts or any(not math.isfinite(x + y) for x, y in pts):
            return
        xs, ys = zip(*pts)
        s = 150 / max(max(xs) - min(xs), max(ys) - min(ys), 1.0e-9)
        cx, cy = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2
        return "vertices", [
            (119 + (x - cx) * s, 89 - (y - cy) * s)
            for x, y in pts[:: max(1, len(pts) // 2000)]
        ]
    if ext in (".ppm", ".pgm"):
        with p.open("rb") as f:
            magic = f.readline(32).strip()
            w, h = map(int, f.readline(64).split())
            if (
                magic not in (b"P5", b"P6")
                or f.readline(16).strip() != b"255"
                or not (0 < w <= 1024 and 0 < h <= 1024)
            ):
                return
            data = f.read()
            if len(data) != w * h * (3 if magic == b"P6" else 1):
                return
            return "image", magic + b"\n%d %d\n255\n" % (w, h) + data
    if ext == ".wav":
        with wave.open(str(p), "rb") as f:
            if f.getsampwidth() != 2 or f.getnchannels() > 8:
                return
            pcm = f.readframes(min(480000, f.getnframes()))
        step = max(1, len(pcm) // 480) * 2
        return "amplitude", [
            max(
                (abs(x[0]) for x in struct.iter_unpack("<h", pcm[i : i + step])),
                default=0,
            )
            / 32768
            for i in range(0, len(pcm), step)
        ]
    if ext == ".avi":
        with p.open("rb") as f:
            data = f.read(4 << 20)
        if data[:4] != b"RIFF" or data[8:12] != b"AVI ":
            return
        i = data.index(b"strf") + 8
        _, w, h, planes, bits, codec = struct.unpack_from("<IiiHHI", data, i)
        if not (
            planes == 1
            and bits == 24
            and codec == 0
            and 0 < w <= 1024
            and 0 < abs(h) <= 1024
        ):
            return
        offset = data.index(b"00db", data.index(b"movi")) + 8
        stride = (3 * w + 3) & ~3
        if len(data) < offset + stride * abs(h):
            return
        rgb = bytearray()
        for y in range(abs(h)):
            start = offset + stride * (h - 1 - y if h > 0 else y)
            row = data[start : start + w * 3]
            for x in range(0, len(row), 3):
                rgb.extend(row[x : x + 3][::-1])
        return "image", b"P6\n%d %d\n255\n" % (w, abs(h)) + bytes(rgb)
    if ext == ".mtl":
        for line in p.read_text().splitlines():
            if line.startswith("Kd "):
                return "colour", "#" + "".join(
                    "%02x" % max(0, min(255, round(255 * float(x))))
                    for x in line.split()[1:4]
                )


def compare(root, changed):
    for rel, value in sorted(
        changed.items(),
        key=lambda x: (
            (".ppm", ".pgm", ".mtl", ".avi", ".wav", ".obj", ".").index(
                Path(x[0]).suffix
            )
            if Path(x[0]).suffix in (".ppm", ".pgm", ".mtl", ".avi", ".wav", ".obj")
            else 9
        ),
    ):
        try:
            a, b = sample(root / rel), sample(value)
            if a and b:
                return rel, a, b
        except (OSError, ValueError, EOFError, OverflowError, struct.error, wave.Error):
            continue


def draw(canvas, media):
    import tkinter as tk

    kind, data = media
    if kind == "image":
        image = tk.PhotoImage(master=canvas, data=data, format="PPM")
        factor = max(1, math.ceil(max(image.width() / 236, image.height() / 176)))
        image = image.subsample(factor)
        zoom = max(1, min(236 // image.width(), 176 // image.height()))
        canvas.preview = image.zoom(zoom)
        canvas.create_image(120, 90, image=canvas.preview)
    elif kind == "vertices":
        for x, y in data:
            canvas.create_line(x, y, x + 1, y + 1, fill="#79d2ff")
    elif kind == "amplitude":
        for i, y in enumerate(data):
            canvas.create_line(i, 90 - 86 * y, i, 90 + 86 * y, fill="#70dbb1")
    elif kind == "colour":
        canvas.configure(bg=data)
