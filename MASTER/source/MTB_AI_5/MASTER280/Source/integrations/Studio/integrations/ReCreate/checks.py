import sys, tempfile, os, json, struct, zlib, wave, zipfile, hashlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from recreate import reconstruct, export, digest, tool, relative
from resources import hierarchy

exe = Path(sys.argv[1]).resolve()
label = sys.argv[2]
n = int(label[:2])


def test(ok):
    if not ok:
        raise AssertionError(label)


def reject(fn):
    try:
        fn()
    except ValueError:
        return
    raise AssertionError("accepted invalid input " + label)


def chunk(k, b):
    return struct.pack(">I", len(b)) + k + b + struct.pack(">I", zlib.crc32(k + b))


png = (
    b"\x89PNG\r\n\x1a\n"
    + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0))
    + chunk(b"IDAT", zlib.compress(b"\0\x81\x77\x66"))
    + chunk(b"IEND", b"")
)
obj = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"


def check(root):
    src = root / "source"
    src.mkdir()
    dest = root / "new"
    doc = src / "scene.mtb"
    cache = root / "cache"
    cache.mkdir()

    def put(path, data):
        p = src / path
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data if isinstance(data, bytes) else data.encode())
        return p

    def document(path=None, kind=0, identity=1, fp="", layer="", extras=False):
        rows = [] if path is None else [f'{identity} 1 {kind} "A" "{path}" "{fp}" 1']
        if extras:
            rows += ['2 1 4 "Line" "voice.wav" "" 1', '3 1 12 "Shot" "video.bin" "" 1']
        value = (
            'MTBHYBRID 9\n"Test" 1 0 0 1 0 1\n'
            + str(len(rows))
            + "\n"
            + "".join(x + "\n" for x in rows)
        )
        value += '1 1 0 1 1\n"private" "1" "learning"\n0\n'
        value += '1\n17 1 1 2 10 0 500 ""\n' if extras else "0\n"
        value += (
            '0 0 1\n"'
            + layer
            + '" 0 0 0 1\n'
            + '"" 0 0 0 1\n' * 63
            + '0\n0\n"MTB_STAGE_STATE_1\n0 0 0\n"\n'
        )
        value += (
            '1\n9 0 500 2 "line" "en"\n"MTBVIDEO_SCENES 1\n1\n7 3 0 500 0 \\"scene\\" \\"thumb.dat\\"\n"\n'
            if extras
            else '0\n"MTBVIDEO_SCENES 1\n0\n"\n'
        )
        put("scene.mtb", value)

    def build(**kw):
        seal = reconstruct(exe, doc, dest, "revision", **kw)
        tool(exe, "verify", dest, seal)
        test(doc.read_bytes() == (dest / doc.name).read_bytes())
        return seal

    def bad(**kw):
        reject(lambda: build(**kw))
        test(not dest.exists())

    def facts(name):
        return json.loads((dest / "MTB_ReCreate60.json").read_text())["resources"][name]

    document()
    if n == 1:
        build()
    elif n == 2:
        put("scene.mtb", "MTBHYBRID 8\n")
        bad()
    elif n == 3:
        dest.mkdir()
        (dest / "prior").write_bytes(b"x")
        reject(build)
        test((dest / "prior").read_bytes() == b"x")
    elif n == 4:
        for name in ("AI/weights.bin", "AI/learning.db"):
            put(name, "protected")
        build()
        test(
            not (dest / "AI").exists()
            and (src / "AI/learning.db").read_bytes() == b"protected"
        )
    elif n == 5:
        seal = build()
        other = root / "second"
        test(reconstruct(exe, doc, other, "revision") == seal)
        (other / doc.name).unlink()
        tool(exe, "verify", dest, seal)
    elif n == 6:
        document(layer="terrain.png")
        put("terrain.png", png)
        build()
        test(facts("terrain.png")["width"] == 1)
    elif n == 7:
        document("missing.bin")
        bad()
    elif n == 8:
        for path in ("../asset", "/asset", "C:/asset", "bad\\asset", "%2e%2e/foo"):
            reject(lambda: relative(path))
    elif n == 9:
        document("a.mtbscene")
        put("a.mtbscene", '{"schema":1,"objects":[{"id":"x","script":"A.MTBSCENE"}]}')
        bad()
    elif n == 10:
        document("linked/foo")
        (cache / "foo").write_bytes(b"x")
        if os.name == "nt":
            import subprocess

            subprocess.run(
                [
                    "cmd.exe",
                    "/d",
                    "/c",
                    "mklink",
                    "/J",
                    str(src / "linked"),
                    str(cache),
                ],
                check=True,
            )
        else:
            (src / "linked").symlink_to(cache, target_is_directory=True)
        bad()
    elif n in (11, 12, 24):
        document("lighting.hlsl")
        put("lighting.hlsl", '#include "a.hlsli"\n#include "b.hlsli"\n')
        put("a.hlsli", '#include "common.hlsli"\n')
        put("b.hlsli", '#include "common.hlsli"\n')
        put("common.hlsli", '#include "a.hlsli"\n' if n == 12 else "float f;")
        build()
        test(len(list(dest.glob("*.hlsli"))) == 3)
        if n == 12:
            test(facts("common.hlsli")["includes"] == ["a.hlsli"])
        if n == 24:
            test(facts("lighting.hlsl")["includes"] == ["a.hlsli", "b.hlsli"])
    elif n == 13:
        document("x.gltf")
        put("x.gltf", '{"asset":{"version":"2.0"},"asset":{}}')
        bad()
    elif n == 14:
        hierarchy({i: i - 1 if i else None for i in reversed(range(20000))})
    elif n == 15:
        reject(lambda: hierarchy({1: 2}))
    elif n in (16, 17, 18, 19, 25):
        document("m.obj")
        if n == 17:
            body = "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nf 1/1 2/2 3/3 4/4\n"
        elif n == 18:
            body = obj.replace("1 2 3", "-3 -2 -1")
        elif n == 19:
            body = obj.replace("1 2 3", "1 2 2")
        elif n == 25:
            body = "usemtl lost\n" + obj
        else:
            body = obj
        put("m.obj", body)
        if n in (19, 25):
            bad()
        else:
            build()
            m = facts("m.obj")
            test(m["normals"][0] == [0, 0, 1] and m["triangles"][0][1][2][0] == 2)
            if n == 17:
                test(len(m["triangles"]) == 2 and m["triangles"][1][1][-1][1] == 3)
    elif n in (20, 57, 60):
        recipe = Path(__file__).with_name("recipe.mtb").read_bytes()
        original = root / "ref.glb"
        file = root / "ref.mtb"
        file.write_bytes(recipe)
        ident, fp = tool(exe, "generate", file, original).split()
        folder = "MTBProp-" + ident + "/"
        put(
            folder + "recipe.mtb",
            recipe if n != 57 else recipe.replace(b" 64 ", b" 72 "),
        )
        document(folder + "model.glb", 7, ident, fp)
        if n == 57:
            bad()
        else:
            seal = build()
            test(
                digest(dest / folder / "model.glb") == digest(original)
                and not (src / folder / "model.glb").exists()
            )
            if n == 60:
                second = root / "again"
                seal2 = reconstruct(exe, dest / doc.name, second, "next")
                tool(exe, "verify", second, seal2)
                tool(exe, "verify", dest, seal)
                test((second / folder / "recipe.mtb").read_bytes() == recipe)
    elif n in (21, 22, 23):
        document("m.obj")
        put("m.obj", "mtllib p.mtl\nusemtl paint\n" + obj)
        put("p.mtl", "newmtl paint\nNs 30\nPm 0.4\nmap_Kd tex.png\n")
        put("tex.png", png if n != 23 else png[:-1] + b"X")
        if n == 23:
            bad()
        else:
            build()
            p = facts("p.mtl")["paint"]
            test(
                p["Pr"] == [0.25]
                if n == 21
                else (dest / p["map_Kd"]).read_bytes() == png
            )
    elif 26 <= n <= 30:
        g = {
            "asset": {"version": "2.0"},
            "nodes": [{"children": [1]}, {}],
            "skins": [{"joints": [1 if n != 28 else 9]}],
        }
        if n in (29, 30):
            put("a.bin", struct.pack("<ffff", 0.25, 1, 2, 3))
            g.update(
                buffers=[dict(uri="a.bin", byteLength=16)],
                bufferViews=[dict(buffer=0, byteLength=16)],
                accessors=[
                    dict(bufferView=0, count=1, componentType=5126, type="SCALAR"),
                    dict(
                        bufferView=0,
                        byteOffset=4,
                        count=1,
                        componentType=5126,
                        type="VEC3",
                    ),
                ],
                animations=[
                    dict(
                        channels=[
                            dict(
                                sampler=0,
                                target=dict(
                                    node=1, path="translation" if n == 29 else "bad"
                                ),
                            )
                        ],
                        samplers=[dict(input=0, output=1)],
                    )
                ],
            )
        put("g.gltf", json.dumps(g))
        document("g.gltf")
        if n in (28, 30):
            bad()
        else:
            build()
            m = facts("g.gltf")
            test(m["parents"]["1"] == 0 and m["skins"][0]["joints"] == [1])
            if n == 29:
                track = m["animations"][0]["decodedTracks"][0]
                test(track["seconds"] == [0.25] and track["samples"] == [[1, 2, 3]])
                put("a.bin", bytes(12))
                reject(lambda: reconstruct(exe, doc, root / "truncated", "bad"))
    elif 31 <= n <= 40:
        item = dict(
            id="x",
            position=[1, 2, 3],
            light=dict(rgb=[1, 1, 0.2], lumens=750),
            box=[1, 2, 3],
            mass=-1 if n == 37 else 5,
            script="logic.lua",
            asset="base.obj",
        )
        g = {
            "schema": 1,
            "objects": [item, dict(id="y", parent="x")],
            "heights": [[0, 1], [1] if n == 33 else [2, 3]],
            "events": [
                {"from": "x", "to": "lost" if n == 39 else "y", "event": "activate"}
            ],
        }
        put("base.obj", obj)
        put("logic.lua", 'error("never execute")')
        put("a.mtbscene", json.dumps(g))
        document("a.mtbscene")
        if n in (33, 37, 39):
            bad()
        else:
            build()
            s = facts("a.mtbscene")
            node = s["objects"][0]
            test(
                {
                    31: len(s["terrain"]["triangles"]) == 2,
                    32: node["light"]["lumens"] == 750,
                    34: node["position"] == [1, 2, 3],
                    35: bool(facts("base.obj")["triangles"]),
                    36: node["box"] == [1, 2, 3] and node["mass"] == 5,
                    38: s["events"] == g["events"],
                    40: (dest / "logic.lua").read_bytes()
                    == (src / "logic.lua").read_bytes(),
                }[n]
            )
    elif 41 <= n <= 45:
        with wave.open(str(src / "voice.wav"), "wb") as w:
            w.setparams((1, 2, 8000, 0, "NONE", ""))
            w.writeframes(bytes(16000))
        document(extras=True)
        put("thumb.dat", "image ref")
        if n != 45:
            put("video.bin", "video ref")
        if n == 42:
            put("voice.wav", (src / "voice.wav").read_bytes()[:-20])
        if n in (42, 45):
            bad()
        else:
            build()
            test(facts("voice.wav")["frames"] == 8000)
            if n == 43:
                test("17 1 1 2 10 0 500" in (dest / doc.name).read_text())
            if n == 44:
                test((dest / "thumb.dat").is_file() and (dest / "video.bin").is_file())
    elif 46 <= n <= 52 or n == 55:
        expected = b"approved"
        sha = hashlib.sha256(expected).hexdigest()
        document("part.dat", fp=sha)
        (cache / sha).write_bytes(b"wrong" if n == 52 else expected)
        calls = []

        def provider(name, h):
            calls.append((name, h))
            if n == 55:
                put("scene.mtb", "external drift")
            return b"wrong" if n in (48, 49) else expected

        if n == 46:
            build(provider=provider, recovery=cache)
            test(not calls)
        if n == 47:
            build(mode="ai", provider=provider)
            test(calls == [("part.dat", sha)])
        if n == 48:
            bad(mode="ai", provider=provider)
        if n == 49:
            build(mode="hybrid", provider=provider, recovery=cache)
            test(calls and (dest / "part.dat").read_bytes() == expected)
        if n == 50:
            bad(mode="hybrid")
        if n == 51:
            put("part.dat", "damaged")
            build(recovery=cache)
            test(
                (src / "part.dat").read_bytes() == b"damaged"
                and digest(dest / "part.dat") == sha
            )
        if n == 52:
            bad(recovery=cache)
        if n == 55:
            bad(mode="ai", provider=provider)
    elif n == 53:
        bad(budget=1)
    elif n == 54:
        seal = build()
        (dest / doc.name).write_bytes(b"drift")
        reject(lambda: tool(exe, "verify", dest, seal))
    elif n == 56:
        doc.chmod(0o444)
        try:
            build()
        finally:
            doc.chmod(0o600)
    elif n in (58, 59):
        document("a.obj")
        put("a.obj", obj)
        seal = build()
        archive = root / "delivery.zip"
        export(exe, dest, seal, archive)
        if n == 59:
            reject(lambda: export(exe, dest, seal, archive))
        else:
            with zipfile.ZipFile(archive) as z:
                z.extractall(root / "unpacked")
            tool(exe, "verify", root / "unpacked", seal)
    else:
        raise AssertionError(n)
    test(not list(root.glob(".recreate-*")))


with tempfile.TemporaryDirectory() as tmp:
    check(Path(tmp))
print("PASS", label)
