"""Owner-operated, offline Windows MASTER session. One writer per workspace."""

import json, os, sys, tempfile, subprocess, uuid
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "Source/integrations/Master"))
from studio100 import (
    Studio,
    routes,
    modes,
    digest,
    fingerprint,
    relative,
    need,
    regular,
    tool,
    apply,
    export,
    reconstruct,
    REPORT,
    local,
)


def command(*args):
    p = subprocess.run(list(map(str, args)), capture_output=True, timeout=900)
    need(
        not p.returncode,
        p.stderr.decode(errors="replace")[:1500] or "Host operation failed",
    )
    return p.stdout.decode("utf8", errors="replace").strip()


def contents(folder):
    return {
        k: digest(local(folder, k))
        for k in json.loads((folder / REPORT).read_bytes())["links"]
        if not k.startswith("Preservation/")
    }


def identifier():
    return "take-" + uuid.uuid4().hex


class Master:
    def __init__(self, build, folder, config="Release"):
        self.build = Path(build).resolve()
        self.attached = None
        self.s = Studio(build, config)
        self.p = self.s.project.with_name("mtb_preserve" + self.s.project.suffix)
        self.reader = self.s.project.with_name("mtb_reopen" + self.s.project.suffix)
        need(
            self.p.is_file() and self.reader.is_file(),
            "Missing preservation or staged reopen tool",
        )
        self.folder = Path(folder).absolute()
        need(
            not any(
                (os.path.lexists(p) and not regular(p))
                or p.name.lower()
                in ("ai", "weights", "learning", "verifiedweights", ".git")
                for p in (self.folder, *self.folder.parents)
            ),
            "Choose a private workspace outside protected folders",
        )
        self.folder.mkdir(exist_ok=True)
        self.state = self.folder / "Studio80.json"
        self.history = []
        self.cursor = -1
        if self.state.exists():
            need(
                regular(self.state) and self.state.stat().st_size < 16 << 20,
                "Invalid session",
            )
            data = json.loads(self.state.read_bytes())
            need(
                data["version"] == 9 and isinstance(data["history"], list),
                "Expected a V9 workspace",
            )
            self.history = data["history"]
            self.cursor = data["cursor"]
            self.verify()
        else:
            need(
                not list(self.folder.iterdir()),
                "Use an empty directory or a Studio workspace",
            )
        self.baseline = digest(self.state) if self.state.exists() else None

    def persist(self, history, pos):
        need(
            (digest(self.state) if self.state.exists() else None) == self.baseline,
            "Workspace modified. Reopen before editing.",
        )
        data = json.dumps(
            dict(version=9, history=history, cursor=pos),
            sort_keys=True,
            allow_nan=False,
        ).encode()
        need(len(data) < 16 << 20, "History limit")
        with tempfile.TemporaryDirectory(dir=self.folder) as tmp:
            stage = Path(tmp) / "next"
            with stage.open("xb") as f:
                f.write(data)
                f.flush()
                os.fsync(f.fileno())
            os.replace(stage, self.state)
        self.baseline = digest(self.state)
        self.history, self.cursor = history, pos

    def entry(self, pos=None):
        i = self.cursor if pos is None else pos
        need(
            type(i) == int and 0 <= i < len(self.history),
            "No revision at this position",
        )
        row = self.history[i]
        name = relative(row["folder"])
        need(
            "/" not in name
            and name.startswith("take-")
            and regular(self.folder / name),
            "Invalid revision",
        )
        return self.folder / name, row["seal"]

    def verify(self, pos=None):
        root, seal = self.entry(pos)
        tool(self.s.bridge, "verify", root, seal)
        command(self.reader, "revision", root / "Project.mtb", seal)
        if (root / "Preservation").exists():
            command(self.p, "verify", root / "Project.mtb")
        return root

    def move(self, delta):
        need(delta in (-1, 1), "One step at a time")
        i = self.cursor + delta
        root = self.verify(i)
        self.persist(self.history, i)
        return root

    def save(self, doc, meta, expected=None):
        dest = self.folder / identifier()
        seal = reconstruct(self.s.bridge, doc, dest, "studio80")
        tool(self.s.bridge, "verify", dest, seal)
        command(self.reader, "revision", dest / "Project.mtb", seal)
        if (dest / "Preservation").exists():
            command(self.p, "verify", dest / "Project.mtb")
        if expected is not None:
            need(contents(dest) == expected, "Resource drift after V9 publication")
        history = self.history[: self.cursor + 1] + [
            dict(folder=dest.name, seal=seal, operation=meta)
        ]
        self.persist(history, len(history) - 1)
        return dest

    def generate(self, **kw):
        with tempfile.TemporaryDirectory(dir=self.folder) as t:
            path = Path(t) / "source"
            if self.attached:
                from live160 import generate

                return generate(self, Path(t), **kw)
            stats = self.s.generate(path, **kw)
            return self.save(
                path / "Project.mtb", dict(action="generate", options=kw, results=stats)
            )

    def recreate(self, file):
        file = Path(file).absolute()
        need(
            regular(file)
            and file.suffix.lower() in (".mtb", ".mtbx")
            and not self.folder.resolve().is_relative_to(file.parent.resolve()),
            "Select an independent V9 project",
        )
        with tempfile.TemporaryDirectory(dir=self.folder) as tmp:
            original = Path(tmp) / "snapshot"
            source_hash = digest(file)
            companions = []
            for name in (file.name + ".editor.json", "Notices.txt", "License.txt"):
                path = file.parent / name
                if os.path.lexists(path):
                    need(
                        regular(path)
                        and path.is_file()
                        and path.stat().st_size <= 4 << 20,
                        "Invalid project companion",
                    )
                    companions.append(name)
            doc = file
            if companions:
                packed = Path(tmp) / "packed"
                command(self.p, "pack", file, packed, *companions)
                doc = packed / "Project.mtb"
                for name in companions:
                    need(
                        digest(file.parent / name) == digest(packed / name),
                        "Companion mismatch",
                    )
            reconstruct(self.s.bridge, doc, original, "source80")
            canonical = original / doc.name
            if doc.name != "Project.mtb":
                need(not (original / "Project.mtb").exists(), "Document conflict")
                canonical = canonical.rename(original / "Project.mtb")
            need(digest(file) == source_hash, "Source changed")
            return self.save(
                canonical,
                dict(action="recreate", original=source_hash),
                contents(original),
            )

    def takes(self):
        return sorted(
            {
                x.split("/")[1]
                for x in self.s.inventory(self.entry()[0])
                if x.startswith("Generated/") and x.count("/") == 2
            }
        )

    def edit(self, recipe, approval=None, inspect_candidate=None):
        root, seal = self.entry()
        with tempfile.TemporaryDirectory(dir=self.folder) as tmp:
            candidate = Path(tmp) / "edit"
            if "take" in recipe:
                report = self.s.revise(
                    root,
                    candidate,
                    seal,
                    **recipe,
                    approval=approval,
                    inspect_candidate=inspect_candidate
                )
            else:
                need(
                    set(recipe) == {"target", "op", "select", "value"},
                    "Invalid component request",
                )
                target = relative(recipe["target"])
                need(
                    not target.startswith("Preservation/")
                    and target in self.s.inventory(root),
                    "Select an editable resource",
                )
                plan = dict(selection=[target], changes=[recipe])
                args = (
                    self.s.editor,
                    self.s.bridge,
                    root / "Project.mtb",
                    candidate,
                    "component80",
                    plan,
                )
                report = apply(*args, preview=True, seal=seal)
                if inspect_candidate and approval is None:
                    from operations import transform

                    output = Path(tmp) / ("visual" + Path(target).suffix)
                    if recipe["op"] == "replace":
                        data = Path(recipe["value"]).read_bytes()
                    else:
                        data = transform(
                            target,
                            (root / target).read_bytes(),
                            recipe["op"],
                            recipe["select"],
                            recipe["value"],
                        )
                    output.write_bytes(data)
                    need(
                        digest(output) == report["hashes"][target]["after"],
                        "Preview differs from staged edit",
                    )
                    inspect_candidate(root, {target: output})
                token = fingerprint([seal, recipe, report["approval"]])
                if approval is not None:
                    need(token == approval, "Review the changed preview")
                    plan.update(
                        expected=report["source"],
                        accept=report["approval"],
                        affected=report["affected"],
                    )
                    report = apply(*args, seal=seal)
                report["approval"] = token
            if approval is None:
                return report
            tool(self.s.bridge, "verify", candidate, report["receipt"])
            before, after = contents(root), contents(candidate)
            need(
                before.keys() == after.keys()
                and set(report["selection"])
                == {k for k in before if before[k] != after[k]},
                "Edit exceeded approved selection",
            )
            indexed = Path(tmp) / "indexed"
            command(
                self.p,
                "studio-revision",
                root / "Project.mtb",
                candidate / "Project.mtb",
                indexed,
                approval,
                *report["selection"]
            )
            command(self.p, "verify", indexed / "Project.mtb")
            tool(self.s.bridge, "verify", root, seal)
            return self.save(
                indexed / "Project.mtb",
                dict(action="reedit", approval=approval, selection=report["selection"]),
                after,
            )

    def export(self, path):
        need(
            not Path(path).resolve().is_relative_to(self.folder.resolve()),
            "Export outside the workspace",
        )
        self.verify()
        return export(self.s.bridge, *self.entry(), path)

    def open_host(self, exe):
        root = self.verify()
        # The host may autosave. Give it a new, writable copy outside history.
        name = self.folder / ("working-" + uuid.uuid4().hex)
        command(self.s.project, "export", root / "Project.mtb", name)
        doc = name / "Project.mtb"
        command(self.s.project, "verify", doc)
        if (root / "Preservation").exists():
            command(self.p, "verify", doc)
        need(
            all(digest(local(name, p)) == h for p, h in contents(root).items()),
            "Incomplete working copy",
        )
        return subprocess.Popen([str(exe), "--studio-open", str(doc)])
