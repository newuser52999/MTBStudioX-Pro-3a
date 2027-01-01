"""Deterministic ZIP64. Publishing is exclusive and never merges into a tree."""

import ctypes, hashlib, json, os, re, shutil, stat, tempfile, unicodedata, zipfile
from contextlib import contextmanager
from pathlib import Path

INDEX = "MTB-Export.json"
LIMIT = 128 << 30


def need(cond, text):
    if not cond:
        raise ValueError(text)


def name(s):
    need(isinstance(s, str) and 0 < len(s.encode()) <= 4096, "invalid path length")
    for p in s.split("/"):
        need(
            p
            and not p.endswith((" ", "."))
            and not re.search(r'[\x00-\x1f<>:"\\|?*]', p),
            "unsafe entry " + s,
        )
        need(
            not re.fullmatch(
                r"con|prn|aux|nul|com[1-9]|lpt[1-9]", p.split(".")[0], re.I
            ),
            "device name",
        )
    return s


def unique(paths):
    seen = set()
    spelling = {}
    for s in paths:
        key = unicodedata.normalize("NFC", name(s)).casefold()
        need(key not in seen, "duplicate " + s)
        seen.add(key)
        parts = s.split("/")
        for i in range(1, len(parts) + 1):
            prefix = "/".join(parts[:i])
            fold = unicodedata.normalize("NFC", prefix).casefold()
            need(spelling.setdefault(fold, prefix) == prefix, "path case collision")
    for key in seen:
        need(
            not any(
                str(parent) != "." and parent.as_posix() in seen
                for parent in Path(key).parents
            ),
            "file as folder",
        )


def regular(p):
    need(
        p.is_file()
        and all(
            not a.is_symlink()
            and not getattr(a.lstat(), "st_file_attributes", 0) & 1024
            for a in (p, *p.parents)
        ),
        "missing or linked file " + str(p),
    )
    return p


def sha(p):
    with regular(p).open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def encoded(data):
    return (
        json.dumps(
            data,
            ensure_ascii=False,
            allow_nan=False,
            sort_keys=True,
            separators=(",", ":"),
        )
        + "\n"
    ).encode()


def transfer(source, target=None):
    h = hashlib.sha256()
    while b := source.read(1 << 20):
        h.update(b)
        if target:
            target.write(b)
    return h.hexdigest()


@contextmanager
def fresh(dest):
    dest = dest.absolute()
    dest.parent.mkdir(parents=True, exist_ok=True)
    need(not os.path.lexists(dest), "destination already exists")
    with tempfile.TemporaryDirectory(prefix=".mtb-out-", dir=dest.parent) as tmp:
        staged = Path(tmp) / "pending"
        yield staged
        if staged.is_file():
            with staged.open("r+b") as f:
                os.fsync(f.fileno())
            os.link(staged, dest)
        elif os.name == "nt":
            os.rename(staged, dest)
        else:
            # Linux RENAME_NOREPLACE also protects an empty destination that appeared late.
            lib = ctypes.CDLL(None, use_errno=True)
            need(hasattr(lib, "renameat2"), "atomic directory publish unavailable")
            if lib.renameat2(-100, os.fsencode(staged), -100, os.fsencode(dest), 1):
                raise OSError(ctypes.get_errno(), "exclusive publish failed")
        if os.name == "posix":
            fd = os.open(dest.parent, os.O_DIRECTORY)
            try:
                os.fsync(fd)
            finally:
                os.close(fd)


class Package:
    def __init__(self, kind, target="portable"):
        self.data = {}
        self.meta = {
            "schema": "MTB-Export/1",
            "projectFormat": 9,
            "kind": kind,
            "target": target,
            "entry": "",
            "files": {},
        }

    def add(self, key, data, pin=None):
        name(key)
        need(key != INDEX and key not in self.data, "duplicate output")
        if isinstance(data, bytes):
            digest = hashlib.sha256(data).hexdigest()
            size = len(data)
        else:
            digest = sha(data)
            size = data.stat().st_size
        need(pin is None or pin == digest, "changed input " + key)
        self.data[key] = data
        self.meta["files"][key] = [size, digest]

    def publish(self, dest, prior=None, validate=None):
        unique([INDEX, *self.data])
        need(self.data, "empty export")
        if prior:
            need(
                prior.is_dir() and not dest.resolve().is_relative_to(prior.resolve()),
                "prior must be a separate verified installation directory",
            )
        old = verify(prior) if prior else None
        reused = 0
        with fresh(dest) as out:
            with zipfile.ZipFile(out, "x", allowZip64=True) as z:

                def write(k, p, size, digest, execute):
                    info = zipfile.ZipInfo(k)
                    info.create_system = 3
                    info.file_size = size
                    info.external_attr = (
                        stat.S_IFREG | (0o755 if execute else 0o644)
                    ) << 16
                    info.compress_type = zipfile.ZIP_DEFLATED
                    with z.open(info, "w", force_zip64=size >= 2**31 - 1) as f:
                        if isinstance(p, bytes):
                            f.write(p)
                        else:
                            with regular(p).open("rb") as s:
                                need(transfer(s, f) == digest, "changed while packing")

                for k, p in sorted(self.data.items()):
                    desc = self.meta["files"][k]
                    if old and old["files"].get(k) == desc:
                        p = prior / k
                        reused += 1
                    write(
                        k,
                        p,
                        *desc,
                        k == self.meta["entry"] and self.meta["kind"] == "game",
                    )
                raw = encoded(self.meta)
                write(INDEX, raw, len(raw), None, False)
            need(verify(out) == self.meta, "readback mismatch")
            if validate:
                validate(out)
        return {
            "bytes": dest.stat().st_size,
            "sha256": sha(dest),
            "entries": len(self.data),
            "reused": reused,
        }


def parse(raw):
    d = json.loads(raw)
    need(
        encoded(d) == raw and d["schema"] == "MTB-Export/1" and d["projectFormat"] == 9,
        "invalid package index",
    )
    files = d["files"]
    need(0 < len(files) <= 100000, "entry limit")
    unique([INDEX, *files])
    need(not d["entry"] or d["entry"] in files, "entry missing")
    total = 0
    for n, h in files.values():
        need(
            type(n) == int and n >= 0 and re.fullmatch("[a-f0-9]{64}", h),
            "invalid record",
        )
        total += n
    need(total <= LIMIT, "package size limit")
    return d


def archive(p, folder=None):
    with zipfile.ZipFile(regular(p)) as z:
        info = z.infolist()
        need(len(info) <= 100001, "entry limit")
        unique(z.namelist())
        for i in info:
            need(
                i.filename == i.orig_filename
                and stat.S_ISREG(i.external_attr >> 16)
                and not i.flag_bits & 1,
                "invalid ZIP type",
            )
        need(z.getinfo(INDEX).file_size <= 32 << 20, "index too large")
        raw = z.read(INDEX)
        d = parse(raw)
        need(set(z.namelist()) == {INDEX, *d["files"]}, "undeclared files")
        if folder:
            folder.mkdir()
            (folder / INDEX).write_bytes(raw)
        for k, (n, h) in d["files"].items():
            need(z.getinfo(k).file_size == n, "wrong length")
            with z.open(k) as s:
                if folder:
                    target = folder / k
                    target.parent.mkdir(exist_ok=True, parents=True)
                    with target.open("xb") as t:
                        actual = transfer(s, t)
                        t.flush()
                        os.fsync(t.fileno())
                    if k == d["entry"] and d["kind"] == "game":
                        target.chmod(0o755)
                else:
                    actual = transfer(s)
            need(actual == h, "bad SHA-256 " + k)
        return d


def verify(p):
    if not p.is_dir():
        return archive(p)
    idx = regular(p / INDEX)
    need(idx.stat().st_size <= 32 << 20, "index too large")
    d = parse(idx.read_bytes())
    seen = set()
    for a in p.rglob("*"):
        need(not a.is_symlink(), "linked content")
        if not a.is_dir():
            seen.add(a.relative_to(p).as_posix())
    need(seen == {INDEX, *d["files"]}, "unexpected directory contents")
    for k, (n, h) in d["files"].items():
        need(
            sha(p / k) == h and (p / k).stat().st_size == n,
            "installed data differs " + k,
        )
    return d


def install(p, dest, pin=None):
    if pin:
        need(sha(p) == pin, "package digest differs")
    with fresh(dest) as tmp:
        d = archive(p, tmp)
        need(verify(tmp) == d, "install readback")
        if pin:
            need(sha(p) == pin, "archive changed")
    return d
