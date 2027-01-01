"""80 acceptance cases on one cumulative candidate. Desktop source tests are static."""

import sys, tempfile, zipfile, json, shutil, hashlib
from pathlib import Path

base = Path(__file__).resolve().parent
sys.path.insert(0, str(base))
from master80 import Master, contents, command, digest, need, tool, routes, regular
from studio_window import request
from project_shell import project, host

rows = []


def case(n, title, passed):
    need(n == len(rows) + 1 and passed, f"V{n} failed {title}")
    print(f"V{n:02} PASS {title}", flush=True)
    rows.append(title)


def fails(fn):
    try:
        fn()
    except (ValueError, FileNotFoundError, RuntimeError):
        return True
    return False


def test(tmp, build, config):
    src = base / "Source"
    diff = json.loads((base / "Evidence/reconciliation.json").read_bytes())
    proof = json.loads((base / "Evidence/preservation.json").read_bytes())
    case(
        1,
        "19 conflicts accounted for",
        len(diff) == 19
        and all(x["generators"] != x["preservation"] for x in diff.values()),
    )
    case(
        2,
        "resolved source hashes",
        all(digest(src / p) == x["resolved"] for p, x in diff.items()),
    )
    case(
        3,
        "39 Clone Mode files",
        len(proof["clone"]) == 39
        and all(
            digest(src / "integrations/Studio" / p) == h
            for p, h in proof["clone"].items()
        ),
    )
    case(
        4,
        "weight bank integrity",
        len(proof["weights"]) == 6
        and all(digest(src / p) == h for p, h in proof["weights"].items()),
    )
    case(
        5,
        "learning snapshot integrity",
        bool(proof["learningSnapshot"])
        and all(digest(src / p) == h for p, h in proof["learningSnapshot"].items()),
    )

    def session(name="workspace"):
        return Master(build, tmp / name, config)

    m = session()
    case(6, "uninitialised history refused", fails(m.verify))
    case(7, "protected folder refused", fails(lambda: session("AI")))
    case(8, "nonempty directory refused", fails(lambda: session(".")))
    case(9, "empty undo refused", fails(lambda: m.move(-1)))
    case(10, "empty redo refused", fails(lambda: m.move(1)))
    files = [m.s.gen, m.s.editor, m.s.bridge, m.s.project, m.p, m.reader]
    case(
        11,
        "six compiled tools",
        all(p.is_file() and p.is_relative_to(build) for p in files),
    )
    originals = {p: digest(p) for p in host.iterdir() if p.is_file()}
    project(tmp / "shell", sys.executable, build)
    main = (tmp / "shell/main.cpp").read_text(encoding="utf8")
    case(
        12, "pinned shell unchanged", all(digest(p) == h for p, h in originals.items())
    )
    case(13, "projected six profile lists", main.count('L"Racing",L"FPS"}') == 5)
    case(
        14,
        "profile chooser bounds",
        main.count(">=mtb::sim_make::engines.size()") == 2 and "CB_GETCOUNT" in main,
    )
    case(
        15,
        "Windows build path projection",
        build.as_posix()
        in (tmp / "shell/studio_config.hpp").read_text(encoding="utf8"),
    )
    generated = m.generate(mode="native", route="all")
    manifest = generated / "Project.mtb"
    original = contents(generated)
    case(16, "native project opens", m.verify() == generated)
    case(17, "V9 only", manifest.read_bytes().startswith(b"MTBHYBRID 9"))
    case(18, "45 unique files", len(original) == 45)
    case(19, "missing input rejected", fails(lambda: m.recreate(tmp / "absent.mtb")))
    case(20, "unsupported extension", fails(lambda: m.recreate(tmp / "bad.txt")))
    other = session("copy")
    clone = other.recreate(manifest)
    case(
        21, "independent reconstruction", clone != generated and other.verify() == clone
    )
    case(
        22, "catalogue byte identity", digest(clone / "Project.mtb") == digest(manifest)
    )
    case(23, "dependency byte identity", contents(clone) == original)
    case(24, "resume reconstructed project", session("copy").verify() == clone)
    case(
        25,
        "bad take rejected",
        fails(lambda: m.edit(dict(take="../wrong", mode="native"))),
    )
    take = next(t for t in m.takes() if "-shape-" in t)
    recipe = dict(take=take, mode="native", seed=985)
    before = m.state.read_bytes()
    from preview80 import compare

    previews = []
    preview = m.edit(
        recipe,
        inspect_candidate=lambda root, changes: previews.append(compare(root, changes)),
    )
    case(
        26,
        "preview leaves history intact",
        m.state.read_bytes() == before
        and previews[0][1][0] == "vertices"
        and previews[0][1] != previews[0][2],
    )
    case(
        27,
        "LOD group selected",
        len(preview["selection"]) == 3 and all(take in p for p in preview["selection"]),
    )
    case(28, "wrong approval rejected", fails(lambda: m.edit(recipe, "bad")))
    edited = m.edit(recipe, preview["approval"])
    case(29, "revision integrity", m.verify() == edited)
    changed = contents(edited)
    case(
        30,
        "exact edit boundary",
        {k for k in original if original[k] != changed[k]} == set(preview["selection"]),
    )
    for i, (r, n) in enumerate(zip(routes, [3, 3, 3, 2, 10, 20, 2, 2]), 31):
        group = [k for k in changed if "-" + r + "-" in k]
        case(
            i,
            r + " registered and reloadable",
            len(group) == n and all(k in m.s.inventory(edited) for k in group),
        )
    case(39, "unique takes", len(set(m.takes())) == 8)
    case(40, "document preserved", contents(generated) == original)
    case(
        41,
        "native receipt",
        all(not v["learned"] for v in m.history[0]["operation"]["results"].values()),
    )
    for n, mode in [(42, "ai"), (43, "hybrid")]:
        a = session("mode-" + mode)
        a.generate(route="text3d", mode=mode)
        v = a.history[0]["operation"]["results"]["text3d"]
        case(
            n,
            mode + " accepted controls",
            v["learned"] > 0 and not v["fallback"] and a.verify().exists(),
        )
    case(
        44,
        "unknown policy refused",
        fails(lambda: request("asset", "remote", 1, 0.5, "")),
    )
    case(
        45, "blank brief defaults", "prompt" not in request("shape", "ai", 2, 0.5, " ")
    )
    case(
        46,
        "Studio menu projection",
        "studio::install(w)" in main and "studio::show(" in main,
    )
    case(
        47,
        "prompt projection",
        "local_ai.studio_prompt()" in main
        and "read(Prompt)"
        in (tmp / "shell/local_ai_panel.hpp").read_text(encoding="utf8"),
    )
    case(
        48,
        "reopen dispatch",
        "studio::consume()" in main and "studio::startup()" in main,
    )
    case(
        49,
        "explicit local brief",
        request("asset", "hybrid", 4, 0.5, " stone ")["prompt"] == "stone",
    )
    case(
        50,
        "incompatible prompt refused",
        fails(lambda: request("character", "ai", 1, 0.5, "stone")),
    )

    def find(name):
        return next(k for k in original if k.endswith("/" + name))

    def edit(k, op, sel, v):
        q = dict(target=k, op=op, select=sel, value=v)
        info = m.edit(q)
        return m.edit(q, info["approval"])

    obj = find("shape-lod0.obj")
    shape = edit(obj, "shift", [0], [0.002, 0, 0])
    case(51, "geometry vertex delta", contents(shape)[obj] != changed[obj])
    material = find("asset.mtl")
    tint = edit(material, "color", [0], [0.2, 0.5, 0.9])
    case(52, "material edit", contents(tint)[material] != original[material])
    tex = find("asset-base.ppm")
    patch = tmp / "color.ppm"
    data = bytearray((tint / tex).read_bytes())
    data[-1] ^= 1
    patch.write_bytes(data)
    painted = edit(tex, "replace", "whole", str(patch))
    case(53, "texture replacement", contents(painted)[tex] == digest(patch))
    case(
        54,
        "index cannot be replaced",
        fails(lambda: edit("Preservation/x", "replace", "whole", str(patch))),
    )
    case(
        55,
        "invalid geometry refused",
        fails(lambda: edit(obj, "scale", [9999999], 1.1)),
    )
    case(
        56,
        "index verified",
        "4 edit records" in command(m.p, "verify", painted / "Project.mtb"),
    )
    case(57, "restart with history", session().verify() == painted)
    case(58, "earliest source unchanged", contents(generated) == original)
    case(
        59,
        "unselected sound preserved",
        contents(painted)[find("original-music.wav")]
        == original[find("original-music.wav")],
    )
    case(
        60,
        "unselected stage preserved",
        contents(painted)[find("navigation.obj")] == original[find("navigation.obj")],
    )
    case(61, "undo", m.move(-1) == tint)
    case(62, "undo survives restart", session().verify() == tint)
    case(63, "redo", m.move(1) == painted)
    case(64, "past end refused", fails(lambda: m.move(1)))
    case(65, "unrecognised direction refused", fails(lambda: m.move(0)))
    case(
        66,
        "seed overflow refused",
        fails(lambda: request("shape", "ai", 2**64, 0.5, "")),
    )
    case(
        67,
        "invalid character proportion",
        fails(lambda: request("character", "hybrid", 4, 1.2, "")),
    )
    case(
        68,
        "empty staging budget rejected",
        fails(
            lambda: m.s.revise(
                *m.entry()[:1], tmp / "reject", m.entry()[1], **recipe, budget=0
            )
        ),
    )
    case(
        69,
        "small staging budget refused",
        fails(
            lambda: m.s.revise(
                painted, tmp / "reject", m.entry()[1], **recipe, budget=1
            )
        ),
    )
    case(70, "no partial output", not (tmp / "reject").exists())
    z = tmp / "portable.zip"
    case(71, "export digest", m.export(z) == digest(z))
    case(72, "existing export protected", fails(lambda: m.export(z)))
    case(73, "internal export refused", fails(lambda: m.export(painted / "bad.zip")))
    with zipfile.ZipFile(z) as f:
        case(
            74,
            "archive CRC and names",
            not f.testzip() and len(f.namelist()) == len(set(f.namelist())),
        )
        f.extractall(tmp / "export")
    case(75, "archive payload", contents(tmp / "export") == contents(painted))
    case(
        76,
        "archive V9 open",
        "46 asset records"
        in command(m.s.project, "verify", tmp / "export/Project.mtb"),
    )
    case(
        77,
        "archive retained edits",
        "4 edit records" in command(m.p, "verify", tmp / "export/Project.mtb"),
    )
    (tmp / "export" / tex).write_bytes(b"damaged")
    case(
        78,
        "tampered export refused",
        fails(lambda: tool(m.s.bridge, "verify", tmp / "export", m.entry()[1])),
    )
    case(
        79,
        "tampered index pins refused",
        fails(lambda: command(m.p, "verify", tmp / "export/Project.mtb")),
    )
    case(
        80,
        "all revisions recoverable",
        len(m.history) == 5 and all(m.verify(i) for i in range(5)),
    )


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="studio80-") as tmp:
        test(
            Path(tmp),
            Path(sys.argv[1]).resolve(),
            sys.argv[2] if len(sys.argv) > 2 else "Release",
        )
