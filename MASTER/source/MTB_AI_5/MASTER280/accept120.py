"""Each numbered acceptance test owns a fresh workspace."""

import os, sys, tempfile, subprocess, time, types, json, struct, zipfile, hashlib
from pathlib import Path

base = Path(__file__).resolve().parent
sys.path.insert(0, str(base))
from master80 import Master, command, need, digest, routes, modes, contents
from master120 import invoke, save_as, extend, publish, verify_package

n = int(sys.argv[1])
build = Path(sys.argv[2]).resolve()
cfg = sys.argv[3] or "Release"
host = Path(sys.argv[4]).resolve(strict=True)
counts = [3, 3, 3, 2, 10, 20, 2, 2]


def refused(fn):
    try:
        fn()
    except (ValueError, RuntimeError, FileExistsError):
        return
    raise ValueError("operation unexpectedly allowed")


def run(t):
    m = Master(build, t / "workspace", cfg)
    m.attached = host
    if 81 <= n <= 104:
        i = (n - 81) % 8
        mode = modes[(n - 81) // 8]
        engine = routes[i]
        original = m.generate(mode="native", route="stage")
        before = contents(original)
        out = extend(m, mode=mode, route=engine, seed=100 + n)
        need(
            contents(original) == before and len(m.takes()) == 2,
            "source or inventory drift",
        )
        (take,) = [p for p in m.takes() if p.endswith(f"-{engine}-{mode}-2")]
        record = m.history[m.cursor]["operation"]["results"]
        need(list(record) == [engine], "Receipt belongs to another route")
        row = record[engine]
        need(
            row["files"] == counts[i]
            and not row["fallback"]
            and (row["learned"] > 0) == (mode != "native"),
            "Unexpected learning or fallback",
        )
        print(
            json.dumps(dict(version=n, engine=engine, mode=mode, **row), sort_keys=True)
        )
        files = list((out / "Generated" / take).iterdir())
        need(
            len(files) == counts[i] and all(p.stat().st_size for p in files),
            "invalid output",
        )
        need(
            m.verify() == out and m.move(-1) == original and m.move(1) == out, "history"
        )
        print(engine, mode, len(files), "resources checked and revision restored")
    elif 105 <= n <= 112:
        i = n - 105
        engine = routes[i]
        root = m.generate(mode="hybrid", route=engine)
        target = publish(m, t / "assets.zip", engine)
        with zipfile.ZipFile(target) as z:
            expected = {
                "Data/Assets/" + k: h
                for k, h in contents(root).items()
                if k.startswith("Generated/")
            }
            found = {
                k: hashlib.sha256(z.read(k)).hexdigest()
                for k in z.namelist()
                if k.startswith("Data/Assets/Generated/")
            }
            need(len(expected) == counts[i] and found == expected, "export mismatch")
        prior = digest(target)
        refused(lambda: publish(m, target, engine))
        need(digest(target) == prior, "existing archive overwritten")
    elif n == 113:
        human = base / "Source/integrations/Master/Human2001/Human2001.mtbx"
        doc = invoke(m, t / "Character", "hybrid", "stage", source=human, host=host)
        for f in (human.parent / "Assets").iterdir():
            need(digest(f) == digest(doc.parent / "Assets" / f.name), "human changed")
        need(
            digest(human.parent / "Notices.txt") == digest(doc.parent / "Notices.txt"),
            "notices",
        )
        need(
            digest(Path(str(human) + ".editor.json"))
            == digest(Path(str(doc) + ".editor.json")),
            "editor settings",
        )
    elif n == 114:
        doc = invoke(
            m,
            t / "Metal",
            "hybrid",
            "asset",
            model="bolt",
            surface="copper",
            uv="lightmap",
            host=host,
        )
        (glb,) = doc.parent.rglob("model.glb")
        b = glb.read_bytes()
        need(
            b[:4] == b"glTF" and len(b) == struct.unpack_from("<I", b, 8)[0],
            "glb header",
        )
        d = json.loads(b[20 : 20 + struct.unpack_from("<I", b, 12)[0]])
        need(
            len(d["scenes"]) == 3
            and len(d["images"]) >= 3
            and all(
                "TEXCOORD_1" in p["attributes"]
                for mesh in d["meshes"]
                for p in mesh["primitives"]
            ),
            "lightmap or material missing",
        )
    elif n == 115:
        for mode in modes:
            for provider in ("v1", "pro", "evolution"):
                command(host, "--master80", "--fight50", mode, provider, "3d", "120")
    elif n == 116:
        m.generate(route="shape", mode="ai")
        save_as(m, t / "東京.mtbx")
        old = digest(t / "東京.mtbx")
        refused(lambda: save_as(m, t / "東京.mtbx"))
        need(digest(t / "東京.mtbx") == old, "Save As overwrite")
    elif n == 117:
        m.generate(route="asset", mode="native")
        other = Master(build, m.folder, cfg)
        m.generate(route="shape", mode="native")
        refused(lambda: extend(other, mode="native", route="stage"))
        refused(lambda: save_as(other, t / "stale.mtbx"))
        need(not (t / "stale.mtbx").exists(), "stale Save As")
        refused(lambda: publish(other, t / "stale.zip"))
        need(not (t / "stale.zip").exists() and m.verify(), "stale state")
    elif n == 118:
        root = m.generate(route="stage", mode="hybrid")
        m2 = extend(m, route="shape", mode="ai")
        again = Master(build, m.folder, cfg)
        need(again.move(-1) == root and again.move(1) == m2, "restart")
        refused(lambda: save_as(again, m.folder / "bad.mtbx"))
        archive = publish(again, t / "editable.zip")
        verify_package(archive)
    elif n == 119:
        os.environ["QT_QPA_PLATFORM"] = "offscreen"
        from live90 import W, Window

        app = W.QApplication([])
        m.generate(route="shape", mode="native")
        window = Window(
            types.SimpleNamespace(
                prompt="generate stage hybrid seed 81", host=str(host), source=""
            ),
            m,
        )
        window.show()
        app.processEvents()
        need(
            all(
                window.buttons[k].isEnabled()
                for k in ("Add take", "Save As", "Editable ZIP", "Engine assets")
            ),
            "inactive controls",
        )
        window.buttons["Add take"].click()
        deadline = time.monotonic() + 240
        while window.job is not None and time.monotonic() < deadline:
            app.processEvents()
            time.sleep(0.01)
        need(
            len(m.takes()) == 2 and any("-stage-hybrid-" in k for k in m.takes()),
            window.status.text(),
        )
        window.close()
    elif n == 120:
        original = m.generate(route="shape", mode="native")
        result = extend(m, route="all", mode="hybrid")
        need(len(m.takes()) == 9 and len(contents(result)) == 48, "combined inventory")
        dest = save_as(m, t / "MASTER.mtbx")
        archive = publish(m, t / "Project.zip")
        need(m.move(-1) == original and m.move(1) == result, "combined history")
        m.folder.rename(t / "Offline")
        need("routes=8" in command(m.reader, "strict", dest), "offline reopen")
        verify_package(archive)
    else:
        raise ValueError("unknown version")
    print("PASS MASTER", n)


with tempfile.TemporaryDirectory(prefix=f"M{n}-") as tmp:
    run(Path(tmp))
