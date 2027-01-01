"""V121–V160. Independent projects with real processes, assets and reader checks."""

import os, sys, tempfile, time, types, json, subprocess, shutil, hashlib, concurrent.futures
from pathlib import Path

base = Path(__file__).resolve().parent
sys.path.insert(0, str(base))
from live160 import tools_at, run, pin_source, Project, classify
from master80 import Master, command, digest, need, routes, modes
from master120 import publish, verify_package

n = int(sys.argv[1])
build = Path(sys.argv[2]).resolve()
host = Path(sys.argv[3]).resolve(strict=True)
cfg = sys.argv[4] if len(sys.argv) > 4 and sys.argv[4] else "Release"
tools = tools_at(build)
counts = [3, 3, 3, 2, 10, 20, 2, 2]


def snapshot(root):
    return {
        p.relative_to(root).as_posix(): digest(p)
        for p in root.rglob("*")
        if p.is_file()
    }


def job(code, dest, src=None, fail=False):
    args = [str(host), "--master160", str(code), str(dest)]
    if src:
        args.append(str(src))
    r = subprocess.run(args, capture_output=True, timeout=1100)
    if fail:
        need(r.returncode in (1, 88), f"unexpected code {r.returncode}")
        return
    need(r.returncode == 0, r.stderr.decode(errors="replace")[:550])
    receipt = json.loads(r.stdout)
    doc = dest / "Project.mtbx"
    need(receipt["document"] == digest(doc), "manifest changed")
    return doc, receipt


def create(t, route="shape"):
    return job(48200 + routes.index(route), t / "base")[0]


def reject(fn):
    try:
        fn()
    except (OSError, ValueError, RuntimeError):
        return
    raise ValueError("expected rejection")


def test(t):
    out = t / "My new project 東京"
    if 121 <= n <= 144:
        m, i = divmod(n - 121, 8)
        mode, key = modes[m], routes[i]
        src = create(t, "stage")
        old = snapshot(src.parent)
        doc, res = job(48200 + 9 * m + i, out, src)
        need((res["mode"], res["engine"], res["take"]) == (mode, key, 2), "misrouted")
        rr = res["results"][key]
        need(
            rr["files"] == counts[i]
            and (rr["learned"] > 0) == (m != 0)
            and not rr["fallback"],
            "wrong sample bank",
        )
        need(snapshot(src.parent) == old, "input changed")
        src.parent.rename(t / "Offline")
        project = Project(tools.export, doc)
        actual = [a for a in project.d["assets"] if f"-{key}-{mode}-2/" in a[1]]
        need(
            len(actual) == counts[i]
            and all(classify(a)[1:] == (key, mode) for a in actual),
            "output catalogue",
        )
        need(
            all(
                project.pins.get(k) == h
                for k, h in old.items()
                if k.startswith("Generated/")
            ),
            "first take",
        )
        command(tools.reader, "strict", doc)
        print("Host", key, mode, rr)
    elif 145 <= n <= 152:
        os.environ["QT_QPA_PLATFORM"] = "offscreen"
        from live90 import Window, W

        i = n - 145
        key = routes[i]
        m = Master(build, out, cfg)
        app = W.QApplication([])
        w = Window(
            types.SimpleNamespace(
                prompt="generate " + key + " hybrid seed 123", host=str(host), source=""
            ),
            m,
        )
        w.show()
        app.processEvents()
        w.buttons["Generate new"].click()
        deadline = time.monotonic() + 1050
        while w.job is not None and time.monotonic() < deadline:
            app.processEvents()
            time.sleep(0.015)
        need(len(m.history) == 1, w.status.text())
        op = m.history[0]["operation"]
        need(
            op.get("host")
            and op["results"][key]["learned"]
            and op["results"][key]["files"] == counts[i],
            "missing host receipt",
        )
        need(
            len(w.files) == counts[i]
            and len(m.takes()) == 1
            and "-" + key + "-hybrid-" in m.takes()[0],
            "visible inventory",
        )
        need(Master(build, out, cfg).verify() == m.verify(), "reload")
        w.close()
        print("Qt host", key, len(w.files), "resources")
    elif n == 153:
        src = base / "Source/integrations/Master/Human2001"
        target = t / "Human"
        shutil.copytree(src, target)
        f = target / "Human2001.mtbx"
        (target / "License.txt").write_bytes(b"Project licence")
        (target / "private.jsonl").write_bytes(b"Local only")
        old = snapshot(target)
        doc, _ = job(48227, out, f)
        need(snapshot(target) == old, "source changed")
        target.rename(t / "offline")
        command(tools.reader, "open", doc)
        for k, h in old.items():
            if k not in ("private.jsonl", f.name):
                need(digest(out / k.replace(f.name, doc.name)) == h, "lost " + k)
        need(not (out / "private.jsonl").exists(), "unrelated learning copied")
    elif n == 154:
        for bad in ("", "-1", "4822", "48199", "48228", "48200extra", "048200"):
            job(bad, out, fail=True)
        job(48227, out, fail=True)
        need(not out.exists(), "invalid request wrote files")
        if os.name == "nt":
            command(host, "--menu160-check")
    elif n == 155:
        src = create(t)
        with concurrent.futures.ThreadPoolExecutor(2) as pool:

            def race(i):
                p = subprocess.run(
                    [host, "--master160", "48227", out, src],
                    capture_output=True,
                    timeout=300,
                )
                return p.returncode

            need(sorted(pool.map(race, range(2))) == [0, 1], "expected one winner")
        old = snapshot(out)
        job(48227, out, src, True)
        need(snapshot(out) == old, "existing output changed")
        command(tools.reader, "strict", out / "Project.mtbx")
    elif n == 156:
        src = create(t)
        for key in ("AI", "Weights", "VerifiedWeights", "learning", ".git"):
            f = t / key
            f.mkdir()
            job(48227, f / "bad", src, True)
            need(not list(f.iterdir()), "profile write")
        job(48227, src.parent / "nested", src, True)
        need(not (src.parent / "nested").exists(), "nested output")
    elif n == 157:
        src = create(t)
        a = next((src.parent / "Generated").rglob("*.obj"))
        a.write_bytes(b"tampered")
        job(48201, out, src, True)
        need(not out.exists(), "bad source was accepted")
        src.write_bytes(b"MTBHYBRID 8\n")
        job(48227, out, src, True)
        need(not out.exists(), "V8 was accepted")
    elif n == 158:
        src = create(t)
        _, _, verify = pin_source(tools.export, src)
        (src.parent / "Notices.txt").write_text("late change")
        reject(verify)
        (src.parent / "Notices.txt").unlink()
        verify()
        src.write_bytes(b"changed")
        reject(verify)
    elif n == 159:
        fake = t / "detached" / host.name
        folder = fake.parent / "Master80"
        folder.mkdir(parents=True)
        shutil.copy2(host, fake)
        (folder / tools.s.gen.name).write_bytes(b"wrong build")
        m = Master(build, t / "workspace", cfg)
        m.attached = fake
        reject(lambda: m.generate(route="shape", mode="native"))
        need(not m.history and not list(m.folder.iterdir()), "mixed worker saved")
        (folder / tools.s.gen.name).unlink()
        reject(lambda: m.generate(route="shape", mode="native"))
        need(not m.history, "missing worker fallback")
    elif n == 160:
        doc, receipt = job(48226, out)
        need(set(receipt["results"]) == set(routes), "batch route")
        need(
            all(
                receipt["results"][r]["files"] == c
                and receipt["results"][r]["learned"] > 0
                for r, c in zip(routes, counts)
            ),
            "incomplete batch",
        )
        copy, _ = job(48227, t / "Portable", doc)
        out.rename(t / "offline")
        need(
            "routes=8" in command(tools.reader, "strict", copy), "lost engine on reopen"
        )
        m = Master(build, t / "workspace", cfg)
        m.recreate(copy)
        need(len(m.takes()) == 8, "studio catalogue")
        archive = publish(m, t / "sealed.zip")
        verify_package(archive)
        print("8 Hybrid engines, 45 resources, offline reopen and editable export")
    else:
        raise ValueError("unknown case")
    print("PASS MASTER", n)


with tempfile.TemporaryDirectory(prefix=f"MASTER{n}-") as d:
    test(Path(d))
