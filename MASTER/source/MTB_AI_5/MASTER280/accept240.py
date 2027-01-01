"""V201–V240. Exercise the desktop command path on independent saved projects."""

from pathlib import Path
import os, sys, json, tempfile, subprocess, zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from master80 import command, need, digest, routes, modes
from live160 import tools_at, exe, Project, classify
from review200 import validate
from package_io import verify
from accept200 import no


def test(n, build, host, tmp, backend):
    need(201 <= n <= 240 and backend in ("cpu", "radeon"), "Unknown test")
    base = 48420 if backend == "cpu" else 48410
    t = tools_at(build)
    preview = exe(build, "mtb_preview200")
    pins = {
        p: digest(p)
        for p in (host, t.export, preview, t.s.gen, t.reader, t.p, t.s.project)
    }

    def call(id, *args):
        return json.loads(command(host, "--master160", str(id), *args))

    def refused(id, *args):
        p = subprocess.run(
            [host, "--master160", str(id), *args], capture_output=True, timeout=180
        )
        need(
            p.returncode == 1 and not p.stdout and b"MASTER job stopped" in p.stderr,
            "Expected an application refusal",
        )

    def snapshot(dir):
        return {
            f.relative_to(dir).as_posix(): digest(f)
            for f in dir.rglob("*")
            if f.is_file()
        }

    def generate(key, mode, name, src=None):
        idx = 8 if key == "all" else routes.index(key)
        out = tmp / name
        r = call(48200 + 9 * modes.index(mode) + idx, out, *([src] if src else []))
        doc = out / "Project.mtbx"
        need(
            r["document"] == digest(doc) and (r["engine"], r["mode"]) == (key, mode),
            "Generator misrouted",
        )
        need(
            set(r["results"]) == set(routes if key == "all" else [key]),
            "Engine coverage",
        )
        for engine, data in r["results"].items():
            need(
                data["files"] == [3, 3, 3, 2, 10, 20, 2, 2][routes.index(engine)]
                and (data["learned"] > 0) == (mode != "native")
                and not data["fallback"],
                "Generator result",
            )
        return doc

    def check(rec, action, expected, archive, doc):
        need(
            rec["action"] == action
            and rec["archive"] == digest(archive)
            and rec["document"] == digest(doc),
            "Incorrect file receipt",
        )
        need(
            rec["host"] == pins[host]
            and rec["generator"] == pins[t.s.gen]
            and rec["device"]["worker"] == pins[preview],
            "Build changed",
        )
        need(rec["device"]["fallback"] is None, "Unexpected preview fallback")
        validate(rec["device"], backend, len(expected))
        need(
            [(s["engine"], s["mode"], s["take"]) for s in rec["items"]] == expected,
            "Wrong output set",
        )
        for s in rec["items"]:
            need(
                all(len(s[k]) == 64 for k in ("resource", "input", "output")),
                "Missing preview digest",
            )

    archive = tmp / "Transfer 東京.zip"
    restored = tmp / "Reopened Ω"
    if n <= 232:
        group, i = divmod(n - 201, 8)
        mode = modes[min(2, group)]
        key = routes[i]
    else:
        mode = "hybrid"
        key = "all" if n == 240 else routes[n - 233]
    prior = None
    if 225 <= n <= 232:
        prior = generate("shape" if key != "shape" else "stage", "native", "Unrelated")
    if n == 235:
        prior = generate(key, "native", "First take")
    doc = generate(key, mode, "Saved Ω", prior)
    folder = doc.parent
    expect = [(k, mode, 2 if prior else 1) for k in (routes if key == "all" else [key])]
    if 225 <= n <= 234 or n == 240:
        (folder / "License.txt").write_bytes(b"Owner supplied licence")
        (folder / "Notices.txt").write_bytes(b"Private test attribution")
        (folder / "Project.mtbx.editor.json").write_text(
            '{"selection":3}', encoding="utf8"
        )
    (folder / "PrivateLearning.jsonl").write_bytes(b"unrelated local record")
    (folder / "training.sqlite").write_bytes(b"fixture only")
    before = snapshot(folder)
    if 225 <= n <= 232:
        result = call(base + 2 + i, archive, doc)
        check(result, key, expect, archive, doc)
        meta = verify(archive)
        p = Project(t.export, doc)
        files = {
            "Data/Assets/" + a[1]: p.pins[a[1]]
            for a in p.d["assets"]
            if classify(a) and classify(a)[1] == key
        }
        files.update({k: before[k] for k in ("License.txt", "Notices.txt")})
        actual = {k: v[1] for k, v in meta["files"].items() if k != "Data/catalog.json"}
        need(meta["kind"] == "assets" and files == actual, "Asset selection differs")
        need(snapshot(folder) == before, "Asset export changed the saved project")
    else:
        if n in (233, 234):
            watched = Project(t.export, doc)
            comp = folder / ("License.txt" if n == 233 else "Project.mtbx.editor.json")
            original = comp.read_bytes()
            comp.write_bytes(b"changed")
            no(watched.check)
            comp.unlink()
            no(watched.check)
            absent = Project(t.export, doc)
            comp.write_bytes(original)
            no(absent.check)
            watched.check()
        if n == 239:
            for part in ("AI", "VerifiedWeights", "Learning", "weights", ".git"):
                private = tmp / part
                private.mkdir()
                refused(base, private / "blocked.zip", doc)
                need(not list(private.iterdir()), "Wrote inside a protected directory")
            refused(base, folder / "nested.zip", doc)
        exported = call(base, archive, doc)
        check(exported, "editable", expect, archive, doc)
        meta = verify(archive)
        need(
            meta["kind"] == "editable" and meta["entry"] == "Project/Project.mtbx",
            "Editable ZIP expected",
        )
        wanted = {
            k: h
            for k, h in before.items()
            if k not in ("PrivateLearning.jsonl", "training.sqlite")
        }
        if n == 235:
            # A second generation leaves the intermediate .mtb and the previous
            # revision's seal alongside the active Windows document. The active
            # seal must match the document. Both complete takes must travel.
            import re

            seals = re.findall(
                r'"(Preservation/[a-f0-9]{64}\.mtbdata)"',
                doc.read_text(encoding="utf8"),
            )
            need(len(seals) == 1 and seals[0] in before, "Missing current seal")
            generated = {k for k in before if k.startswith("Generated/")}
            for tag in ("1-text3d-native-1", "1-text3d-hybrid-2"):
                need(
                    sum(k.startswith("Generated/" + tag + "/") for k in generated) == 3,
                    "Incomplete take on disk",
                )
            need(len(generated) == 6, "Unexpected take contents")
            wanted = {k: before[k] for k in generated | {doc.name, seals[0]}}
        need(
            {k: v[1] for k, v in meta["files"].items()}
            == {"Project/" + k: h for k, h in wanted.items()},
            "Unexpected archive contents",
        )
        if n == 236:
            refused(base, archive, doc)
            need(digest(archive) == exported["archive"], "Archive replaced")
        if n == 237:
            bad = tmp / "assets.zip"
            call(base + 2 + routes.index(key), bad, doc)
            refused(base + 1, restored, bad)
            need(not restored.exists(), "Opened an assets-only package")
        if n == 238:
            bad = tmp / "damaged.zip"
            bad.write_bytes(archive.read_bytes()[:-120])
            refused(base + 1, restored, bad)
            need(not restored.exists(), "Partial restoration")
        need(before == snapshot(folder), "Source changed")
        folder.rename(tmp / "offline")
        result = call(base + 1, restored, archive)
        fresh = restored / "Project.mtbx"
        check(result, "restore", expect, archive, fresh)
        need(
            result["items"] == exported["items"] and snapshot(restored) == wanted,
            "Relocated bytes or preview changed",
        )
        archive.rename(tmp / "offline.zip")
        command(t.reader, "strict", fresh)
        if n == 236:
            refused(base + 1, restored, tmp / "offline.zip")
            need(snapshot(restored) == wanted, "Existing copy replaced")
        if n == 235:
            need(
                len(Project(t.export, fresh).d["assets"]) == 6, "Dropped previous take"
            )
        if n == 240:
            need(
                len(Project(t.export, fresh).d["assets"]) == 45,
                "Incomplete asset inventory",
            )
            need(len({r["output"] for r in result["items"]}) == 8, "Repeated previews")
            roundtrip = tmp / "roundtrip.zip"
            second = call(base, roundtrip, fresh)
            need(
                second["archive"] == exported["archive"],
                "Repeated export changed bytes",
            )
        result["exportDevice"] = exported["device"]
    need(all(digest(k) == h for k, h in pins.items()), "Binary changed")
    return dict(version=n, **result)


if __name__ == "__main__":
    n, build, host, backend = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="MTB" + n + "-") as directory:
        print(
            json.dumps(
                test(
                    int(n),
                    Path(build).resolve(),
                    Path(host).resolve(),
                    Path(directory),
                    backend,
                ),
                sort_keys=True,
            )
        )
