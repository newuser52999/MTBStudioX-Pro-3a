"""Host memory and scratch-space admission for a single local export worker."""

import os, shutil
from pathlib import Path

MiB = 1024 * 1024


def ram():
    if os.name == "nt":
        import ctypes

        class Status(ctypes.Structure):
            _fields_ = [("length", ctypes.c_uint32), ("load", ctypes.c_uint32)] + [
                (k, ctypes.c_uint64)
                for k in (
                    "total",
                    "available",
                    "page",
                    "freepage",
                    "virtual",
                    "freevirtual",
                    "extra",
                )
            ]

        s = Status()
        s.length = ctypes.sizeof(s)
        if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s)):
            return s.available
    elif Path("/proc/meminfo").is_file():
        for row in Path("/proc/meminfo").read_text().splitlines():
            if row.startswith("MemAvailable:"):
                return int(row.split()[1]) * 1024
    return None


def estimate(size, mode):
    # Budget for staging a ZIP plus clean readback. Streaming keeps the
    # compression buffer independent of the logical size of the project.
    if size < 0:
        raise ValueError("Invalid payload size")
    return (
        (size * 11 + 9) // 10 + (32 * MiB if mode == "game" else 0) + 16 * MiB,
        size + 32 * MiB if mode in ("editable", "game") else 0,
    )


def volume(path):
    path = Path(path).absolute()
    while not path.exists() and path.parent != path:
        path = path.parent
    return path.stat().st_dev, shutil.disk_usage(path).free


def admit(size, mode, path, temp, available=None):
    room = ram() if available is None else available
    if room is not None and room < 128 * MiB:
        raise ValueError("Memory pressure. Close other jobs and retry.")
    a, b = estimate(size, mode)
    dev, free = volume(path)
    dev2, other = volume(temp)
    if free < a + (b if dev == dev2 else 0) or (dev != dev2 and other < b):
        raise ValueError("Insufficient space for temporary export and verification")
    return a, b
