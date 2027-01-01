import sys, tempfile, struct, json, wave, math, zlib, zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from reedit import perform, apply, History, tool, digest, export, parse, reconstruct, REPORT

editor, bridge, label = sys.argv[1:4]
n = int(label[:2])


def ok(x):
    if not x:
        raise AssertionError(label)


def reject(f):
    try:
        f()
    except ValueError:
        return
    raise AssertionError("unexpected success " + label)


def chunk(k, b):
    return struct.pack(">I", len(b)) + k + b + struct.pack(">I", zlib.crc32(k + b))


def png(color):
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(bytes([0, color, 77, 66])))
        + chunk(b"IEND", b"")
    )


def create(src):
    src.mkdir()
    (src / "AI").mkdir()
    (src / "AI/weights.bin").write_bytes(b"weight")
    (src / "AI/learning.db").write_bytes(b"learning")
    (src / "base.obj").write_bytes(
        b"mtllib p.mtl\nusemtl body\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nf 1/1 2/2 3/3\n"
    )
    (src / "p.mtl").write_bytes(
        b"newmtl body\nKd 1 1 1\nPr 0.4\nPm 0.1\nmap_Kd t.png\n"
    )
    (src / "t.png").write_bytes(png(99))
    (src / "logic.lua").write_bytes(b"-- inactive")
    (src / "video.bin").write_bytes(b"video reference")
    with wave.open(str(src / "voice.wav"), "wb") as w:
        w.setparams((1, 2, 8000, 0, "NONE", ""))
        w.writeframes(struct.pack("<h", 100) * 8000)
    scene = dict(
        schema=1,
        objects=[
            dict(
                id="car",
                position=[0, 0, 0],
                mass=1,
                box=[1, 1, 1],
                light=dict(rgb=[1, 1, 1], lumens=10),
            ),
            dict(id="gate"),
        ],
        events=[{"from": "car", "to": "gate", "event": "open"}],
        heights=[[0, 0], [0, 0]],
    )
    (src / "world.mtbscene").write_text(json.dumps(scene))
    g = dict(
        asset={"version": "2.0"},
        nodes=[
            {"name": "hip", "children": [1]},
            {"translation": [1, 0, 0], "children": [2]},
            {"translation": [1, 0, 0]},
            {"name": "face", "weights": [0], "mesh": 0},
            {"name": "eye"},
            {"name": "hair"},
            {"name": "coat"},
        ],
        meshes=[
            dict(
                primitives=[dict(attributes={"POSITION": 2}, targets=[{"POSITION": 2}])]
            )
        ],
        buffers=[dict(uri="a.bin", byteLength=52)],
        bufferViews=[dict(buffer=0, byteLength=52)],
        accessors=[
            dict(bufferView=0, componentType=5126, type=t, byteOffset=o, count=c)
            for t, o, c in [("SCALAR", 0, 1), ("VEC3", 4, 1), ("VEC3", 16, 3)]
        ],
        animations=[
            dict(
                channels=[dict(sampler=0, target=dict(node=1, path="translation"))],
                samplers=[dict(input=0, output=1)],
            )
        ],
    )
    (src / "rig.gltf").write_text(json.dumps(g))
    (src / "a.bin").write_bytes(
        struct.pack("<13f", 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0)
    )
    doc = (
        'MTBHYBRID 9\n"Project" 1 0 0 1 0 1\n6\n'
        + "".join(
            f'{i} 1 {kind} "Item{i}" "{path}" "" 1\n'
            for i, (kind, path) in enumerate(
                [
                    (0, "base.obj"),
                    (4, "voice.wav"),
                    (12, "video.bin"),
                    (0, "rig.gltf"),
                    (1, "world.mtbscene"),
                    (5, "logic.lua"),
                ],
                1,
            )
        )
        + '1 1 0 1 1\n"local" "1" "training"\n0\n1\n17 1 1 2 10 0 500 ""\n0 0 1\n'
        + '"" 0 0 0 1\n' * 64
        + '1\n11 1\n"root" -1 0 0 0 0 0 0 1 1 1 1\n0\n"MTB_STAGE_STATE_1\n0 0 0\n"\n1\n9 0 500 2 "line" "en"\n'
        '"MTBVIDEO_SCENES 1\n1\n7 3 0 500 0 \\"scene\\" \\"\\"\n"\n'
    )
    file = src / "project.mtb"
    file.write_bytes(doc.encode())
    return file


def change(target, op, sel, v):
    return dict(target=target, op=op, select=sel, value=v)


def test(root):
    src = root / "src"
    out = root / "out"
    doc = create(src)

    def snapshot():
        return {p: digest(p) for p in src.rglob("*") if p.is_file()}

    if n == 5:
        doc.write_bytes(b"MTBHYBRID 8\n")
    before = snapshot()
    shift = change("base.obj", "shift", [0], [0, 0, 1])
    changes = [shift]
    session = "@session"
    two = change(session, "dialogue", 9, "revised")
    rig = "rig.gltf"
    world = "world.mtbscene"
    ops = {
        10: ("base.obj", "shift", [99], [1, 1, 1]),
        11: ("lost.obj", "shift", [0], [1, 1, 1]),
        12: ("p.mtl", "roughness", [0], 0.9),
        13: ("p.mtl", "roughness", [0], 0.9),
        14: ("p.mtl", "roughness", [0], 0.9),
        15: ("BASE.obj", "shift", [0], [0, 1, 0]),
        17: ("base.obj", "uv", [1], [0.1, 0.2]),
        18: ("base.obj", "scale", [1, 2], 2),
        19: ("base.obj", "flip", [0], True),
        20: ("base.obj", "shift", [0], [1, 0, 0]),
        21: ("p.mtl", "color", [0], [0.2, 0.3, 0.4]),
        22: ("p.mtl", "roughness", [0], 0.3),
        23: ("p.mtl", "metallic", [0], 0.4),
        24: ("t.png","paint",[0,0,1,1],[2,77,66]),
        25: ("p.mtl", "roughness", [0], 2),
        26: (rig, "morph", [3, 0], 0.5),
        27: (rig, "rotation", 4, [0, 1, 0, 1]),
        28: (rig, "translation", 5, [0, 1, 0]),
        29: (rig, "node_scale", 6, [2, 1, 1]),
        30: (rig, "morph", [3, 0], 1.5),
        31: (session, "bone", 11, [0, 1, 2, 3]),
        32: (rig, "ik", [0, 1, 2], [[1, 1, 0], [0, 0, 1]]),
        33: (rig, "ik", [0, 1, 2], [[5, 0, 0], [0, 0, 1]]),
        34: (rig, "interpolation", [0, 0], "STEP"),
        35: (rig, "rotation", 4, [0] * 4),
        36: (world, "height", [[1, 0]], 3),
        37: (world, "light", "car", 60),
        38: (world, "position", "gate", [1, 2, 3]),
        39: (session, "camera", 0, [1, 2, 2]),
        40: (session, "layer", 1, [3, 4, 0.4]),
        41: (world, "mass", "car", 25),
        42: (world, "box", "car", [1, 3, 4]),
        43: (world, "event", 0, "close"),
        44: (world, "event", 3, "open"),
        45: ("logic.lua", "replace", "whole", b'error("never execute")'),
        46: ("voice.wav", "gain", [0, 2], 1.5),
        47: (session, "clip_move", 17, [40]),
        48: (session, "clip_trim", 17, [60, 300]),
        49: (session, "scene_trim", 7, [10, 200]),
        50: (session, "dialogue", 9, "hello"),
        64: ("base.obj", "shift", [0], [0, 0, 0]),
    }
    if n in ops:
        changes = [change(*ops[n])]
    if n in (9, 69, 70):
        changes.append(two)
    if n == 66:
        changes.append(change(session, "clip_move", 999, [2]))
    plan = dict(selection=sorted(set(c["target"] for c in changes)), changes=changes)
    if n in (14, 21, 22, 23, 25):
        plan["affected"] = ["base.obj"]
    if n == 24:
        plan["affected"] = ["base.obj", "p.mtl"]
    if n == 3:
        doc.chmod(0o444)
    if n == 4:
        out.mkdir()
        (out / "keep").write_bytes(b"original")
    if n == 6:
        plan["selection"] = []
    if n == 7:
        plan["changes"].append(two)
    if n == 8:
        plan["selection"] *= 2
    calls = []

    def provider(op, sel, v):
        calls.append(op)
        if n == 53:
            raise RuntimeError("unavailable")
        if n == 55:
            sel.append(1)
        return [0, 0, 2]

    settings = {}
    if n in (51, 52, 53, 55):
        settings["provider"] = provider
    if n in (52, 54, 55):
        plan["mode"] = "ai"
    if n == 53:
        plan["mode"] = "hybrid"
    if n==55:
        reject(lambda:perform("bone",11,[0,1,2,3],"ai",lambda *args:[1,2,3,4],lambda v:v))
    if n == 58:
        plan["accept"] = "incorrect"
    if n == 61:
        settings["budget"] = 2
    if n == 63:
        settings["seal"] = "wrong"
    if n == 65:
        settings["cancel"] = lambda: True

    def run(**kw):
        return apply(editor, bridge, doc, out, "revision", plan, **settings, **kw)

    if n in (
        4,
        5,
        6,
        7,
        8,
        10,
        11,
        13,
        15,
        20,
        25,
        30,
        33,
        35,
        44,
        54,
        58,
        61,
        63,
        64,
        65,
        66,
    ):
        reject(run)
        if n == 4:
            ok((out / "keep").read_bytes() == b"original")
        else:
            ok(not out.exists())
    elif n in (12, 56):
        p = run(preview=True)
        ok(not out.exists() and p["changed"])
        if n == 12:
            ok(p["affected"] == ["base.obj"])
    else:
        if n == 57:
            plan["accept"] = run(preview=True)["approval"]
        if n == 62:
            sealed = root / "sealed"
            settings["seal"] = reconstruct(bridge, doc, sealed, "base")
            doc = sealed / doc.name
        r = run()
        tool(bridge, "verify", out, r["receipt"])
        result = out / doc.name
        content = result.read_text()
        ok('"training"' in content and not (out / "AI").exists())
        ok(r["changed"] and r["unchanged"] >= 6)
        for name in parse((out / REPORT).read_bytes())["links"]:
            if name not in plan["selection"]:
                ok(digest(out / name) == digest(src / name))
        if n in (9, 69, 70):
            ok("revised" in content and "base.obj" in r["changed"])
        if n in (16, 51, 53, 55):
            ok((out / "base.obj").read_text().splitlines()[3] == "v 1 0 0")
        if n == 17:
            ok("vt 1.1" in (out / "base.obj").read_text())
        if n == 18:
            ok("v 2 0 0" in (out / "base.obj").read_text())
        if n == 19:
            ok("f 3/3 2/2 1/1" in (out / "base.obj").read_text())
        if n == 24:
            ok((out / "t.png").read_bytes() == png(2))
        if n == 32:
            nodes = parse((out / rig).read_bytes())["nodes"]
            a, b = [nodes[i]["translation"] for i in (1, 2)]
            ok(
                abs(math.hypot(*a) - 1) < 1e-12
                and abs(math.hypot(*b) - 1) < 1e-12
                and math.dist([x + y for x, y in zip(a, b)], [1, 1, 0]) < 1e-12
            )
        if n == 46:
            ok(
                struct.unpack_from("<hhh", (out / "voice.wav").read_bytes(), 44)
                == (150, 150, 100)
            )
        for case, part in [
            (31, '"root" -1 1 2 3'),
            (39, "1 2 2\n"),
            (40, '"" 0.4'),
            (47, "17 1 1 2 40"),
            (48, "17 1 1 2 10 60 300"),
            (49, "7 3 10 200"),
            (50, '"hello"'),
        ]:
            if n == case:
                ok(part in content)
        if n == 51:
            ok(not calls)
        if n == 52:
            ok(calls == ["shift"] and "v 0 0 2" in (out / "base.obj").read_text())
        if n == 53:
            ok(r["routes"] == ["fallback"])
        if n in (59, 60, 67, 70):
            second = root / "second"
            p = dict(
                selection=[session], changes=[change(session, "scene_move", 7, [30])]
            )
            res = apply(editor, bridge, result, second, "second", p, seal=r["receipt"])
            h = History(bridge)
            h.accept(out, r["receipt"])
            h.accept(second, res["receipt"])
            if n == 60:
                result.write_bytes(b"broken")
                reject(lambda: h.move(-1))
                ok(h.cursor == 1)
            else:
                ok(
                    h.move(-1) == out
                    and h.move(1) == second
                    and "7 3 0 500 30" in (second / doc.name).read_text()
                )
        if n in (68, 70):
            z = root / "a.zip"
            export(bridge, out, r["receipt"], z)
            with zipfile.ZipFile(z) as f:
                f.extractall(root / "again")
            tool(bridge, "verify", root / "again", r["receipt"])
    if n == 3:
        doc.chmod(0o600)
    ok(before == snapshot() and not list(root.glob(".edit70-*")))


with tempfile.TemporaryDirectory() as d:
    test(Path(d))
print("PASS", label)
