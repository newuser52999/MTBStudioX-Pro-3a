"""Independent V9 projects. Use the same entry, worker, catalogue and pixels as the desktop."""

import json, os, sys, subprocess, tempfile, copy
from pathlib import Path

base = Path(__file__).resolve().parent
sys.path.insert(0, str(base))
os.environ["QT_QPA_PLATFORM"] = "offscreen"
from master80 import routes, modes, digest, command, need
from live160 import tools_at, exe, Project
from review200 import (
    raster,
    selection,
    validate,
    sha,
    process,
    SIZE,
    check_pixels,
    window,
    W,
)


def no(fn):
    try:
        fn()
    except (ValueError, RuntimeError):
        return
    raise ValueError("Expected rejection")


def test(n, build, host, t, device):
    need(device in ("cpu", "radeon"), "Explicit test backend required")
    tools = tools_at(build)
    preview = exe(build, "mtb_preview200")
    linked = exe(host.parent / "Master80", "mtb_generate")
    watch = [
        host,
        preview,
        linked,
        tools.s.gen,
        tools.reader,
        tools.export,
        tools.s.project,
        tools.p,
    ]
    pins = {p: digest(p) for p in watch}
    need(pins[linked] == pins[tools.s.gen], "Wrong generator")

    def snapshot(root):
        return {f.relative_to(root): digest(f) for f in root.rglob("*") if f.is_file()}

    def call(id, *args):
        return json.loads(command(host, "--master160", str(id), *args))

    def generate(mode, key, folder, src=None):
        idx = 8 if key == "all" else routes.index(key)
        dest = t / folder
        reply = call(48200 + 9 * modes.index(mode) + idx, dest, *([src] if src else []))
        doc = dest / "Project.mtbx"
        need(
            reply["document"] == digest(doc)
            and (reply["mode"], reply["engine"]) == (mode, key),
            "Generator mismatch",
        )
        need(
            set(reply["results"]) == set(routes if key == "all" else [key]),
            "Wrong generator coverage",
        )
        for k, stats in reply["results"].items():
            need(
                stats["files"] == [3, 3, 3, 2, 10, 20, 2, 2][routes.index(k)]
                and (stats["learned"] > 0) == (mode != "native")
                and not stats["fallback"],
                "Wrong generator bank",
            )
        return doc

    def saved(doc):
        before = snapshot(doc.parent)
        target = t / "Portable 王"
        data = call(48227, target, doc)
        need(before == snapshot(doc.parent), "Save As changed source")
        doc.parent.rename(t / "Original offline")
        file = target / "Project.mtbx"
        need(data["document"] == digest(file), "Portable receipt")
        command(tools.reader, "strict", file)
        return file

    def render(doc, expected):
        before = snapshot(doc.parent)
        row = call(48301 if device == "radeon" else 48303, doc)
        need(
            row["document"] == digest(doc) and row["host"] == pins[host],
            "Host mismatch",
        )
        info = row["device"]
        validate(info, device, len(expected))
        need(
            info["fallback"] is None and info["worker"] == pins[preview],
            "Substituted preview",
        )
        actual = [(r["engine"], r["mode"], r["take"]) for r in row["items"]]
        need(actual == expected, "Wrong take " + str(actual))
        project = Project(tools.export, doc)
        picked = selection(project)
        need(len(picked) == len(expected), "Unexpected catalogue count")
        for (_, _, _, relative), item in zip(picked, row["items"]):
            need(
                item["resource"] == digest(project.root / relative)
                and item["input"] == sha(raster(project.root / relative))
                and len(item["output"]) == 64,
                "Wrong preview source",
            )
        need(before == snapshot(doc.parent), "Preview changed saved data")
        return row

    if 161 <= n <= 192:
        group, i = divmod(n - 161, 8)
        mode = modes[min(2, group)]
        key = routes[i]
        doc = generate(mode, key, "Édition 東京")
        if group == 3:
            original = render(doc, [(key, mode, 1)])
            doc = saved(doc)
        report = render(doc, [(key, mode, 1)])
        if group == 3:
            need(original["items"] == report["items"], "Pixels changed after Save As")
    elif n == 193:
        first = generate("native", "shape", "a")
        before = snapshot(first.parent)
        doc = generate("ai", "shape", "b", first)
        need(before == snapshot(first.parent), "Prior take changed")
        report = render(doc, [("shape", "ai", 2)])
        need(len(Project(tools.export, doc).d["assets"]) == 6, "Lost first take")
    elif n == 194:
        doc = generate("native", "stage", "a")
        doc = generate("hybrid", "text3d", "b", doc)
        doc = generate("ai", "asset", "c", doc)
        report = render(
            saved(doc),
            [("text3d", "hybrid", 2), ("stage", "native", 1), ("asset", "ai", 3)],
        )
    elif 195 <= n <= 199:
        doc = generate("hybrid", routes[n - 195], "Original")
        report = render(doc, [(routes[n - 195], "hybrid", 1)])
        if n == 195:
            file = next((doc.parent / "Generated").rglob("*.obj"))
            file.write_bytes(file.read_bytes()[:-1])
            no(lambda: call(48302, doc))
            doc.write_bytes(b"MTBHYBRID 8\n")
            no(lambda: call(48302, doc))
        elif n == 196:
            for params, data in [
                (("cpu", "1"), b"x" * (SIZE - 1)),
                (("cpu", "1"), b"x" * (SIZE + 1)),
                (("cpu", "9"), b""),
                (("gpu", "1"), b""),
                (("cpu", "0"), b""),
            ]:
                p = subprocess.run(
                    [preview, *params], input=data, capture_output=True, timeout=30
                )
                need(
                    p.returncode in (2, 3, 5, 6) and not p.stdout,
                    "Malformed batch was accepted",
                )
        elif n == 197:
            fake = copy.deepcopy(report["device"])
            fake["vendor"] = 0x1414
            no(lambda: validate(fake, "radeon", 1))
            fake["vendor"] = 0x1002
            fake["samples"] = 0
            no(lambda: validate(fake, "radeon", 1))
            if os.name != "nt":
                no(lambda: call(48301, doc))
            fallback = call(48303, doc)
            validate(fallback["device"], "cpu", 1)
        elif n == 198:
            p = Project(tools.export, doc)
            frame = raster(p.root / selection(p)[0][-1])
            info, outputs = process(preview, [frame], device)
            bad = bytearray(outputs[0])
            bad[0] ^= 128
            no(lambda: check_pixels(frame, bad, 1))
            need(
                sha(outputs[0]) == report["items"][0]["output"],
                "Replayed output differs",
            )
        else:
            p = Project(tools.export, doc)
            key = selection(p)[0][-1]
            (p.root / key).write_bytes(b"changed")
            no(p.check)
            no(lambda: call(48302, doc))
            no(lambda: call(48302, doc, t / "unused"))
            need(not (t / "unused").exists(), "Unexpected output")
    elif n == 200:
        doc = saved(generate("hybrid", "all", "Full"))
        report = render(doc, [(k, "hybrid", 1) for k in routes])
        p = Project(tools.export, doc)
        frames = [raster(p.root / f) for _, _, _, f in selection(p)]
        info, outs = process(preview, frames, device)
        need(
            [sha(o) for o in outs] == [a["output"] for a in report["items"]],
            "Batch changed",
        )
        need(len(set(map(sha, outs))) == 8, "Duplicate output")
        app = W.QApplication.instance() or W.QApplication([])
        view = window(report["items"], outs, info)
        view.show()
        app.processEvents()
        need(
            len(view.cards) == 8 and not view.grab().isNull(),
            "Preview grid incomplete",
        )
        back, prev, nxt = view.controls
        for i, button in enumerate(view.cards):
            button.click()
            app.processEvents()
            need(
                view.pages.currentIndex() == 1
                and button.text().startswith(view.caption.text() + " "),
                "Wrong preview opened",
            )
            nxt.click()
            need(
                view.cards[(i + 1) % 8].text().startswith(view.caption.text() + " "),
                "Next preview",
            )
            prev.click()
            need(
                button.text().startswith(view.caption.text() + " "), "Previous preview"
            )
            back.click()
            need(view.pages.currentIndex() == 0, "Return to overview")
        view.close()
        p.check()
    else:
        raise ValueError(n)
    need(all(digest(path) == h for path, h in pins.items()), "Program changed")
    return dict(version=n, generator=pins[linked], **report)


if __name__ == "__main__":
    n, build, host, device = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="M" + n + "-") as tmp:
        print(
            json.dumps(
                test(
                    int(n),
                    Path(build).resolve(),
                    Path(host).resolve(),
                    Path(tmp),
                    device,
                ),
                sort_keys=True,
            )
        )
