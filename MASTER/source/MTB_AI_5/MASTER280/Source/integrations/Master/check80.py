"""V41..V80 integration checks, each with its own temporary project."""

from pathlib import Path
import hashlib, re, shutil, subprocess, sys, tempfile, zipfile

base = Path(__file__).resolve().parent
studio = base.parent / "Studio/integrations"
human = base / "Human2001/Human2001.mtbx"
engines = "character shape text3d stage asset video movie music".split()
version = int(sys.argv[1])
worker, project, host, probe, wave, png, edit, bridge, preserve = map(
    Path, sys.argv[2:]
)


def need(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def run(*args, code=0):
    r = subprocess.run(args, capture_output=True, timeout=360 if version == 77 else 240)
    msg = (r.stdout + r.stderr).decode("utf8", "replace")
    print(Path(args[0]).name, r.returncode, msg.strip(), flush=True)
    need(r.returncode == code, f"unexpected result for {args!r}")
    return msg


def dig(p):
    with p.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def tree(root):
    return {p.relative_to(root): dig(p) for p in root.rglob("*") if p.is_file()}


def damage(path):
    with path.open("r+b") as f:
        i = path.stat().st_size // 2
        f.seek(i)
        byte = f.read(1)[0]
        f.seek(i)
        f.write(bytes([byte ^ 1]))


def check(doc):
    need(doc.read_bytes().splitlines()[0] == b"MTBHYBRID 9", "format changed")
    run(project, "verify", doc)


def portable(doc, dest):
    before = tree(doc.parent)
    run(project, "export", doc, dest)
    need(before == tree(doc.parent), "export touched original")
    doc.parent.rename(doc.parent.with_name("offline"))
    check(dest / "Project.mtb")
    for p, h in before.items():
        if p.parts[0] in ("Generated", "Assets"):
            need(dig(dest / p) == h, "export drift " + str(p))


def test(n, t):
    out = t / "first project"
    doc = out / "Project.mtb"
    dest = t / "copy"
    store = t / "store"
    if n in (41, 42):
        run(worker, out, "native", "stage")
        check(doc)
        old = tree(out)
        dest.mkdir()
        copy = dest / "Résumé-東京.mtbx"
        if n == 42:
            copy.write_bytes(b"keep")
            prior = tree(dest)
            run(project, "save-as", doc, copy, code=4)
            need(prior == tree(dest), "existing destination changed")
        else:
            run(project, "save-as", doc, copy)
            check(copy)
            need(tree(out) == old, "Save As changed source")
            out.rename(t / "offline")
            check(copy)
        return
    if n in (43, 44):
        shutil.copytree(human.parent, out)
        doc = out / human.name
        check(doc)
        raw = doc.read_text()
        for asset in (out / "Assets").iterdir():
            raw = re.sub(
                r'("Assets/' + re.escape(asset.name) + r'" ")fnv1a64:[0-9a-f]+',
                lambda m: m.group(1) + "sha256:" + dig(asset),
                raw,
            )
        need(raw.count("sha256:") == 2, "digest fixture")
        doc.write_bytes(raw.encode())
        check(doc)
        damage(out / "Assets" / ("Portrait.png" if n == 43 else "Human2001.glb"))
        run(project, "verify", doc, code=3)
        run(project, "save-as", doc, t / "bad.mtbx", code=3)
        need(not (t / "bad.mtbx").exists(), "published corrupt media")
        return
    if 45 <= n <= 48:
        run(worker, out, "native", "shape")
        run(project, "checkpoint", doc, store, "first")
        objects = tree(store / "objects")
        need(bool(objects), "missing objects")
        if n == 46:
            msg = run(project, "checkpoint", doc, store, "second")
            need(
                "new object bytes 0" in msg
                and re.search(r"reused blocks [1-9]", msg)
                and tree(store / "objects") == objects,
                "duplicate object",
            )
        elif n == 47:
            damage(store / "objects" / next(iter(objects)))
            run(project, "restore", store, "first", dest, code=4)
            need(not dest.exists(), "partial restore")
        else:
            out.rename(t / "offline")
            if n == 45:
                run(project, "restore", store, "first", dest)
            else:
                shutil.copyfile(store / "v-first.idx", store / "v-newer.idx")
                damage(store / "v-newer.idx")
                need(
                    "Recovered first"
                    in run(project, "recover", store, dest, "newer", "first"),
                    "fallback failed",
                )
            check(dest / "Project.mtb")
            need(
                tree(t / "offline" / "Generated") == tree(dest / "Generated"),
                "restored files differ",
            )
        return
    if n == 49:
        need("26/26" in run(wave), "layout coverage")
        return
    if n == 50:
        need("Save As safeguards failed=0/2" in run(png), "PNG safeguards")
        return
    if 51 <= n <= 60:
        mode = ("native", "ai", "hybrid")[min(2, (n - 51) // 3)]
        run(worker, out, mode, "stage", "--windows")
        doc = doc.with_suffix(".mtbx")
        check(doc)
        before = tree(out)
        run(probe, str(n), doc)
        need(before == tree(out), "simulation modified V9")
        return
    if 61 <= n <= 66:
        cat = "oak cabin rover sprite animation sound".split()[n - 61]
        run(
            worker,
            out,
            ("native", "ai", "hybrid")[(n - 61) % 3],
            "asset",
            "--category",
            cat,
        )
        check(doc)
        (meta,) = out.rglob("category.mtb")
        need(meta.read_text().splitlines()[1].split()[0] == cat, "wrong category")
        if n == 64:
            need((meta.parent / "sprite.bmp").read_bytes()[:2] == b"BM", "sprite")
        if n == 65:
            need(
                len((meta.parent / "motion.csv").read_text().splitlines()) == 482,
                "animation",
            )
        if n == 66:
            need((meta.parent / "effect.wav").read_bytes()[8:12] == b"WAVE", "sound")
        portable(doc, dest)
        return
    if n == 67:
        before = tree(human.parent)
        run(worker, out, "hybrid", "asset", "--model", "turbine", "--source", human)
        (model,) = out.rglob("model.glb")
        need(model.read_bytes()[:4] == b"glTF", "missing GLB")
        for a, b in [
            ("Notices.txt", "Notices.txt"),
            ("Project.mtbx.editor.json", "Human2001.mtbx.editor.json"),
        ]:
            need(dig(out / a) == dig(human.parent / b), "project companion")
        run(preserve, "verify", doc.with_suffix(".mtbx"))
        check(doc)
        check(doc.with_suffix(".mtbx"))
        need(
            tree(human.parent) == before
            and tree(out / "Assets") == tree(human.parent / "Assets"),
            "model drift",
        )
        return
    if n in (68, 69, 70):
        run(worker, out, "native", "shape")
        before = tree(out)
        if n == 70:
            archive = t / "clone.zip"
            msg = run(
                sys.executable,
                "-I",
                "-B",
                studio / "ReCreate/recreate.py",
                bridge,
                doc,
                dest,
                "Clone80",
                "--archive",
                archive,
            )
            run(bridge, "verify", dest, msg.split("Project receipt ")[1].split()[0])
            with zipfile.ZipFile(archive) as z:
                need(
                    z.testzip() is None and len(z.namelist()) == len(set(z.namelist())),
                    "bad archive",
                )
            need(tree(dest / "Generated") == tree(out / "Generated"), "clone drift")
        else:
            sys.path.insert(0, str(studio / "ReEdit"))
            from reedit import apply

            rel = next(out.rglob("shape-lod0.obj")).relative_to(out).as_posix()
            plan = dict(
                mode="local",
                selection=[rel],
                changes=[dict(op="shift", target=rel, select=[0], value=[0, 0, 0.01])],
            )
            args = (edit, bridge, doc, dest, "Edit80", plan)
            report = apply(*args, preview=True)
            need(not dest.exists(), "preview wrote project")
            plan.update(
                expected=report["source"],
                affected=report["affected"],
                accept=report["approval"],
            )
            if n == 69:
                plan["changes"][0]["value"][2] = 0.02
                try:
                    apply(*args)
                except Exception as e:
                    need(
                        "different preview" in str(e) and not dest.exists(),
                        "wrong refusal",
                    )
                else:
                    raise RuntimeError("accepted stale preview")
            else:
                result = apply(*args)
                run(bridge, "verify", dest, result["receipt"])
                need(dig(dest / rel) != dig(out / rel), "edit missing")
                for path, h in before.items():
                    if path.as_posix() != rel and path != Path(doc.name):
                        need(dig(dest / path) == h, "unselected change")
        if n != 69:
            check(dest / doc.name)
        need(tree(out) == before, "source changed")
        return
    if 71 <= n <= 78:
        engine = engines[n - 71]
        for mode in ("native", "ai", "hybrid"):
            path = t / (mode + " World")
            run(host, "--master80", path, mode, engine)
            check(path / "Project.mtbx")
            run(preserve, "verify", path / "Project.mtbx")
            (group,) = (path / "Generated").iterdir()
            need(
                group.name.endswith("-" + engine + "-" + mode + "-1")
                and any(group.iterdir()),
                "wrong route",
            )
        return
    if n == 79:
        run(host, code=23)
        run(host, "plain.mtbx", code=23)
        run(probe, "79", "quote")
        for bad in [
            ("native", "asset", "--model", "missing"),
            ("native", "unknown"),
            ("remote", "asset"),
            ("native", "stage", "--category", "oak"),
        ]:
            run(host, "--master80", out, *bad, code=1)
            need(not out.exists(), "invalid request created output")
        return
    need(n == 80, "unknown test")
    before = tree(human.parent)
    run(host, "--master80", out, "hybrid", "all", "--source", human)
    doc = doc.with_suffix(".mtbx")
    check(doc)
    groups = list((out / "Generated").iterdir())
    need(
        len(groups) == 8 and {g.name.split("-")[1] for g in groups} == set(engines),
        "missing or repeated engine",
    )
    need(
        tree(human.parent) == before
        and tree(out / "Assets") == tree(human.parent / "Assets"),
        "model changed",
    )
    need(len(tree(out / "Generated")) == 45, "media inventory")
    run(preserve, "verify", doc)
    portable(doc, dest)
    run(preserve, "verify", dest / "Project.mtb")


with tempfile.TemporaryDirectory(prefix=f"MTB{version}-") as d:
    test(version, Path(d))
    print("PASS MASTER", version)
