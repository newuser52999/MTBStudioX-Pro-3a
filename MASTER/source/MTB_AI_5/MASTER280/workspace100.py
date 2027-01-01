"""One V9 workspace for the Windows MASTER companion and headless callers."""

from pathlib import Path
import hashlib, json, os, re, shutil, sys, tempfile, time, uuid
from contextlib import contextmanager

sys.path.insert(0, str(Path(__file__).resolve().parent / "Source/integrations/Export"))
from package_io import sha, regular, encoded, fresh, need, install, verify, name, unique
from export import Project, ROUTES, STUDIOS, DESKTOP, ADAPTERS
from formats import run, PROFILES, SOUND, FILM, IMAGES
from master80 import command
from budget100 import admit


def ident(data):
    return hashlib.sha256(encoded(data)).hexdigest()


def path_guard(path):
    path = Path(path).absolute()
    for x in (path, *path.parents):
        need(
            x.name.casefold()
            not in {".git", "verifiedweights", "learning", "weights", "ai"}
            and x.name != "..",
            "Protected path",
        )
        if os.path.lexists(x):
            need(
                not x.is_symlink()
                and not getattr(x.lstat(), "st_file_attributes", 0) & 1024,
                "Linked folder",
            )
    return path


def output(path, *roots):
    dst = path_guard(path)
    need(dst.name and not os.path.lexists(dst), "Choose a new destination")
    need(
        not any(dst.resolve().is_relative_to(r.resolve()) for r in roots),
        "Output overlaps workspace or project",
    )
    return dst


@contextmanager
def exclusive(path):
    # An OS lock expires on crash. The lock file is not the lock.
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a+b") as handle:
        handle.seek(0)
        if os.name == "nt":
            import msvcrt

            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl

            fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield


def summary(p):
    return dict(
        format=9,
        profile=p.d["profile"],
        sealed=p.d["sealed"],
        assets=len(p.d["assets"]),
        physics=p.d["physics"],
        players=p.d["players"],
        playable=p.d["playable"],
        bytes=sum((p.root / k).stat().st_size for k in p.pins),
    )


def signature(p):
    # Save As may canonicalise text and detach the revision envelope. Preserve the
    # actual V9 fields and every declared asset independently of their directory.
    return ident({k: v for k, v in p.d.items() if k != "files"})


def check_transfer_files(archive, restoring, project, reported):
    """Reconcile the host result with the ZIP before publishing the staging area."""
    index = verify(archive)
    files = index["files"]
    need(type(reported) is int and reported == len(files), "Transfer count mismatch")
    if not restoring:
        return
    entry = index["entry"]
    need(
        index["kind"] == "editable" and index["target"] == "portable"
        and Path(entry).parent == Path("Project") and entry in files,
        "Expected editable transfer",
    )
    expected = {}
    for key, (_, digest) in files.items():
        need(key.startswith("Project/"), "Unexpected transfer root")
        relative = key[len("Project/"):]
        if key == entry:
            relative = "Project.mtbx"
            # Legacy Save As may reserialize the V9 document. The native
            # copy validates its fields and the caller checks the new digest.
            if entry != "Project/Project.mtbx":
                digest = project.pins[relative]
        elif key == entry + ".editor.json":
            relative = "Project.mtbx.editor.json"
        need(relative not in expected, "Transfer name collision")
        expected[relative] = digest
    need(project.pins == expected, "Transfer content mismatch")
    actual = set()
    for path in project.root.rglob("*"):
        need(
            not path.is_symlink() and not getattr(path.lstat(), "st_file_attributes", 0) & 1024,
            "Linked transfer path",
        )
        if not path.is_dir():
            actual.add(path.relative_to(project.root).as_posix())
    need(actual == set(expected), "Unexpected transfer files")


def attach_missing(p, folder):
    for key, h in p.pins.items():
        if (
            key == p.file.name
            or key.startswith("MTB_RECORE_")
            or key in ("MTB_CLONE_MANIFEST.txt", "MTB_ReCreate60.json")
        ):
            continue
        dest = folder / key
        if not dest.exists() and key in (
            "Notices.txt",
            "License.txt",
            p.file.name + ".editor.json",
        ):
            with regular(p.root / key).open("rb") as a, dest.open("xb") as b:
                shutil.copyfileobj(a, b)
        need(sha(dest) == h, "Changed dependency " + key)


class Workspace:
    def __init__(self, build, studio, config="Release"):
        self.m = studio
        self.build = Path(build).resolve()
        self.root = path_guard(studio.folder)
        self.config = config
        ext = studio.s.project.suffix
        here = Path(build).resolve() / "export"
        self.tool = next(
            (
                d / ("mtb_export" + ext)
                for d in (here / config, here)
                if (d / ("mtb_export" + ext)).is_file()
            ),
            None,
        )
        need(
            self.tool is not None,
            "Build the MASTER studio_tools target with Export V100",
        )
        self.player = regular(self.tool.with_name("mtb_player" + ext))
        self.store = self.root / "Recovery100"
        self.host = "windows" if os.name == "nt" else "linux"

    def open(self, source):
        src = path_guard(source)
        if src == self.m.state:
            need(
                self.m.baseline and sha(src) == self.m.baseline,
                "Workspace changed. Reopen Studio.",
            )
            self.m.verify()
        else:
            need(
                src.suffix.lower() in (".mtb", ".mtbx") or src.name == "Studio80.json",
                "Choose a V9 file or revision",
            )
        p = Project(self.tool, src)
        unique(p.pins)
        return p

    def save_as(self, source, destination):
        p = self.open(source)
        dest = output(destination, self.root, p.workspace)
        with fresh(dest) as tmp:
            tmp.mkdir()
            doc = tmp / p.file.name
            command(self.m.s.project, "save-as", p.file, doc)
            attach_missing(p, tmp)
            q = self.open(doc)
            need(signature(q) == signature(p), "Save As changed V9 contents")
            p.check()
        return dest / p.file.name

    def portable(self, source, destination):
        """Use the V160 copy route and publish only after V100 readback succeeds."""
        from live160 import run

        p = self.open(source)
        dst = output(destination, self.root, p.workspace)
        admit(summary(p)["bytes"], "editable", dst, tempfile.gettempdir())
        host = self.m.attached
        with fresh(dst) as stage:
            if host:
                host = regular(Path(host).absolute())
                worker = host.parent / "Master80" / self.m.s.gen.name
                pins = {x: sha(x) for x in (host, worker, self.m.s.gen)}
                need(pins[worker] == pins[self.m.s.gen], "Worker mismatch")
                receipt = json.loads(
                    command(host, "--master160", "48227", stage, p.file)
                )
                need(
                    all(sha(k) == h for k, h in pins.items()),
                    "Host changed during copy",
                )
            else:
                receipt = run(self.build, None, "copy", "save", stage, p.file)
            doc = stage / "Project.mtbx"
            need(
                receipt["mode"] == "copy"
                and receipt["engine"] == "save"
                and receipt["document"] == sha(doc),
                "Copy receipt mismatch",
            )
            restored = self.open(doc)
            need(signature(restored) == signature(p), "Different V9 project")
            for _, key, _ in p.d["assets"]:
                need(restored.pins.get(key) == p.pins[key], "Changed asset " + key)
            for key in ("Notices.txt", "License.txt", p.file.name + ".editor.json"):
                if key in p.pins:
                    name = (
                        doc.name + ".editor.json"
                        if key.endswith(".editor.json")
                        else key
                    )
                    need(sha(stage / name) == p.pins[key], "Changed companion " + key)
            need(
                not (stage / "MTB_RECORE_SHA256").exists(),
                "Working copy cannot be a revision",
            )
            restored.check()
            p.check()
        return dst / "Project.mtbx"

    def _store(self, source):
        # A revision cursor may change, but its recovery stream stays with the
        # workspace. Only a digest of the original absolute path is recorded.
        return path_guard(
            self.store / ident(os.path.normcase(str(Path(source).absolute())))[:32]
        )

    def revisions(self, source):
        store = self._store(source)
        if not store.exists():
            return []
        return sorted(
            [
                p.stem
                for p in store.glob("*.json")
                if re.fullmatch("[0-9]{20}-[a-f0-9]{12}", p.stem)
            ],
            reverse=True,
        )

    def checkpoint(self, source):
        p = self.open(source)
        store = self._store(source)
        need(not store.is_relative_to(p.root), "Use an independent workspace")
        with exclusive(path_guard(store / "writer.lock")):
            p.check()
            pin = ident(p.pins)
            prev = self.revisions(source)
            for prior in prev:
                try:
                    old = self._receipt(store, prior)
                    if old["snapshot"] == pin:
                        self._verify_restore(store, old)
                        p.check()
                        return prior
                    break
                except (
                    ValueError,
                    KeyError,
                    OSError,
                    RuntimeError,
                    TypeError,
                    IndexError,
                ):
                    pass  # A damaged revision cannot suppress a fresh checkpoint.
            label = f"{time.time_ns():020d}-{uuid.uuid4().hex[:12]}"
            command(self.m.s.project, "checkpoint", p.file, store / "history", label)
            rec = dict(
                version=9, label=label, snapshot=pin, semantic=signature(p), extras={}
            )
            # V50 owns the catalogue. Keep only unregistered companions separately.
            with tempfile.TemporaryDirectory(dir=store) as t:
                restored = Path(t) / "copy"
                command(self.m.s.project, "restore", store / "history", label, restored)
                for key in ("Notices.txt", "License.txt", p.file.name + ".editor.json"):
                    if key not in p.pins or (restored / key).exists():
                        continue
                    h = p.pins[key]
                    blob = path_guard(store / "companions" / h)
                    if not blob.exists():
                        with fresh(blob) as staged:
                            shutil.copyfile(p.root / key, staged)
                            need(sha(staged) == h, "Changed companion")
                    need(sha(blob) == h, "Damaged companion")
                    rec["extras"][
                        (
                            "Project.mtb.editor.json"
                            if key.endswith(".editor.json")
                            else key
                        )
                    ] = h
                self._validate_restore(store, rec, restored)
            p.check()
            with fresh(store / (label + ".json")) as out:
                out.write_bytes(encoded(dict(data=rec, hash=ident(rec))))
            return label

    def _receipt(self, store, label):
        need(re.fullmatch("[0-9]{20}-[a-f0-9]{12}", label), "Unknown recovery label")
        f = regular(store / (label + ".json"))
        need(f.stat().st_size <= 8192, "Invalid recovery record")
        record = json.loads(f.read_bytes())
        need(
            isinstance(record, dict) and isinstance(record.get("data"), dict),
            "Invalid recovery record",
        )
        rec = record["data"]
        need(isinstance(rec.get("extras"), dict), "Invalid recovery companions")
        need(
            rec["label"] == label
            and rec["version"] == 9
            and record["hash"] == ident(rec),
            "Changed recovery record",
        )
        return rec

    def _validate_restore(self, store, rec, folder):
        for k, h in rec["extras"].items():
            need(
                k in ("Project.mtb.editor.json", "Notices.txt", "License.txt")
                and re.fullmatch("[0-9a-f]{64}", h),
                "Invalid sidecar",
            )
            with regular(store / "companions" / h).open("rb") as src, (folder / k).open(
                "xb"
            ) as dst:
                shutil.copyfileobj(src, dst)
            need(sha(folder / k) == h, "Corrupted companion")
        doc = folder / "Project.mtb"
        p = self.open(doc)
        need(signature(p) == rec["semantic"], "Recovered V9 differs")
        command(self.m.reader, "strict" if p.d["sealed"] else "open", doc)

    def _verify_restore(self, store, rec):
        with tempfile.TemporaryDirectory(dir=store) as t:
            folder = Path(t) / "test"
            command(
                self.m.s.project, "restore", store / "history", rec["label"], folder
            )
            self._validate_restore(store, rec, folder)

    def restore(self, source, destination, label=None):
        store = self._store(source)
        dst = output(destination, self.root, Path(source).absolute().parent)
        labels = [label] if label else self.revisions(source)
        need(labels, "No checkpoints found")
        errors = []
        for key in labels:
            try:
                rec = self._receipt(store, key)
                with fresh(dst) as tmp:
                    command(self.m.s.project, "restore", store / "history", key, tmp)
                    self._validate_restore(store, rec, tmp)
                return dst / "Project.mtb", key, errors
            except (OSError, ValueError, RuntimeError, KeyError, TypeError) as exc:
                errors.append((key, str(exc)))
        raise ValueError("No verified recovery. " + str(errors[:2]))

    def transfer(self, source, destination, action, backend="auto"):
        """Validate the receipt before exposing a private V240 transfer."""
        from transfer240 import dispatch
        from master80 import routes
        from review200 import validate, selection
        from windows_host import exe

        need(backend in ("auto", "radeon", "cpu"), "Unknown device")
        actions = ["editable", "restore", *routes]
        need(action in actions, "Unknown transfer")
        restore = action == "restore"
        p = None if restore else self.open(source)
        src = regular(path_guard(source)) if restore else p.file
        dst = output(destination, self.root, *(() if restore else (p.workspace,)))
        need(restore or dst.suffix.lower() == ".zip", "Choose a new ZIP")
        initial = sha(src)
        host = Path(self.m.attached).absolute() if self.m.attached else None
        worker = regular(exe(self.build, "mtb_preview200"))
        pins = {
            f: sha(f)
            for f in (host or self.tool, worker, self.m.s.gen, self.tool, self.m.reader)
        }
        if host:
            peer = regular(exe(host.parent / "Master80", "mtb_generate"))
            pins[peer] = sha(peer)
            need(pins[peer] == pins[self.m.s.gen], "Mismatched generator")
        with fresh(dst) as pending:
            temp = pending if restore else pending.with_suffix(".zip")
            if host:
                code = {"auto": 48400, "radeon": 48410, "cpu": 48420}[
                    backend
                ] + actions.index(action)
                row = json.loads(command(host, "--master160", str(code), temp, src))
            else:
                row = dispatch(
                    self.build, None, "deliver-" + backend, action, temp, src
                )
            need(
                row["action"] == action
                and row["host"] == pins[host or self.tool]
                and row["generator"] == pins[self.m.s.gen],
                "Transfer host mismatch",
            )
            archive = src if restore else temp
            if restore:
                p = self.open(temp / "Project.mtbx")
            need(
                sha(archive) == row["archive"] and sha(p.file) == row["document"],
                "Transfer receipt mismatch",
            )
            info = row["device"]
            if info is not None:
                device = info["backend"]
                need(
                    device in ("cpu", "radeon") and info["worker"] == pins[worker],
                    "Wrong transfer worker",
                )
                need(
                    backend == "auto"
                    or (backend == device and info["fallback"] is None),
                    "Unexpected fallback",
                )
                expected = [
                    (k, m, i, p.pins[f])
                    for k, m, i, f in selection(p)
                    if action not in routes or k == action
                ]
                need(
                    expected
                    and expected
                    == [
                        (r["engine"], r["mode"], r["take"], r["resource"])
                        for r in row["items"]
                    ],
                    "Transfer inventory mismatch",
                )
                validate(info, device, len(expected))
            else:
                need(
                    backend == "auto"
                    and not row["items"]
                    and not any(k.startswith("Generated/") for k in p.pins),
                    "Missing preview",
                )
            check_transfer_files(archive, restore, p, row["files"])
            p.check()
            need(
                sha(src) == initial and all(sha(k) == h for k, h in pins.items()),
                "Transfer inputs changed",
            )
            if not restore:
                temp.rename(pending)
        return dict(row, path=str(dst / "Project.mtbx" if restore else dst))

    def saved_outputs(self, project, backend="auto"):
        """Check one preview per current engine against the pinned V9 catalogue."""
        from review200 import review, selection, validate
        from windows_host import exe

        need(backend in ("cpu", "radeon", "auto"), "Unknown preview backend")
        project.check()
        expected = selection(project)
        worker = regular(exe(self.build, "mtb_preview200"))
        host = regular(Path(self.m.attached).absolute()) if self.m.attached else None
        pins = {x: sha(x) for x in (worker, self.tool, self.m.s.gen, self.m.reader)}
        if host:
            linked = regular(exe(host.parent / "Master80", "mtb_generate"))
            pins.update({host: sha(host), linked: sha(linked)})
            need(pins[linked] == pins[self.m.s.gen], "Wrong generator")
            code = {"auto": "48302", "cpu": "48303", "radeon": "48301"}[backend]
            report = json.loads(command(host, "--master160", code, project.file))
        else:
            report = review(self.build, self.tool, backend, project.file)
        need(all(sha(p) == h for p, h in pins.items()), "Preview program changed")
        need(
            isinstance(report, dict)
            and report.get("host") == pins[host or self.tool]
            and report.get("document") == project.pins[project.file.name],
            "Wrong preview document",
        )
        info = report["device"]
        device = info["backend"]
        need(
            device in ("cpu", "radeon") and info["worker"] == pins[worker],
            "Wrong preview worker",
        )
        if backend != "auto":
            need(
                device == backend and info["fallback"] is None,
                "Preview fallback refused",
            )
        validate(info, device, len(expected))
        items = report["items"]
        need(len(items) == len(expected), "Missing engine preview")
        for item, (key, mode, take, path) in zip(items, expected):
            need(
                (item["engine"], item["mode"], item["take"], item["resource"])
                == (key, mode, take, project.pins[path]),
                "Wrong preview resource",
            )
            need(
                all(re.fullmatch("[a-f0-9]{64}", item[k]) for k in ("input", "output")),
                "Invalid preview digest",
            )
        project.check()
        return report

    def export(
        self,
        source,
        destination,
        mode,
        choice="",
        media="",
        sdl=None,
        prior=None,
        *,
        backend="auto",
    ):
        p = self.open(source)
        dst = output(destination, self.root, p.workspace)
        if mode == "media":
            admit(0, mode, dst, tempfile.gettempdir())
            return p.media(media, dst, choice)

        # Use the actual selected payload, not every unrelated project file.
        def capacity(pkg):
            admit(
                sum(row[0] for row in pkg.meta["files"].values()),
                "editable" if mode == "reviewed" else mode,
                dst,
                tempfile.gettempdir(),
            )

        if mode == "reviewed":
            need(
                not choice and not media and not sdl,
                "Preview requires the full project",
            )
            before = self.saved_outputs(p, backend)

            def compare(entry):
                restored = self.open(entry)
                need(
                    restored.pins == p.pins and signature(restored) == signature(p),
                    "Relocated contents differ",
                )
                device = before["device"]
                after = self.saved_outputs(restored, device["backend"])
                need(
                    all(
                        before[key] == after[key]
                        for key in ("items", "document", "host")
                    )
                    and all(
                        device[k] == after["device"][k]
                        for k in ("backend", "worker", "vendor", "device", "driver")
                    ),
                    "Relocated previews differ",
                )
                p.check()
                return {
                    "backend": device["backend"],
                    "fallback": device["fallback"],
                    "items": before["items"],
                    "device": device["device"],
                    "worker": device["worker"],
                    "driver": device["driver"],
                }

            return p.publish(
                dst, prior, preflight=capacity, mode="editable", verify_edit=compare
            )
        kwargs = {"mode": mode}
        if mode == "assets":
            kwargs.update(selection=choice if choice != "all" else None)
        if mode == "game":
            need(
                choice in (self.host, "steam-" + self.host)
                or (self.host == "linux" and choice == "steam-deck"),
                "Build on the target OS",
            )
            kwargs.update(target=choice, player=self.player, sdl=sdl)
        if mode == "handoff":
            kwargs.update(target=choice)
        return p.publish(dst, prior, preflight=capacity, **kwargs)

    def install(self, archive, destination, pin=None):
        dst = output(destination, self.root)
        with fresh(dst) as tmp:
            info = install(archive, tmp, pin)
            if info["kind"] == "editable":
                self.open(tmp / info["entry"])
        return info

    def reopen(self, source):
        # Import into a fresh immutable revision using the V80 history writer.
        p = self.open(source)
        p.check()
        if p.file.parent.parent == self.root and p.file.parent.name.startswith("take-"):
            need(
                self.m.entry()[0] == p.file.parent,
                "Select this revision through history",
            )
            return self.m.verify()
        return self.m.recreate(p.file)
