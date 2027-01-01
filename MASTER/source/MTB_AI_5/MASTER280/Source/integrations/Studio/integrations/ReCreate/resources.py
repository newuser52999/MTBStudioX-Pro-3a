"""Portable reconstruction readers. Data only. Never load a project's scripts."""

import json, math, struct, wave, zlib, re
from pathlib import Path


def need(ok, msg):
    if not ok:
        raise ValueError(msg)


def numbers(seq, n):
    need(
        isinstance(seq, (list, tuple))
        and len(seq) == n
        and all(
            type(x) in (int, float) and math.isfinite(x) and abs(x) < 1e15 for x in seq
        ),
        "invalid numeric vector",
    )
    return seq


def unique(pairs):
    out = {}
    for k, v in pairs:
        need(k not in out, "duplicate JSON key")
        out[k] = v
    return out


def parse(data):
    def bad(x):
        raise ValueError("nonfinite JSON")

    def real(x):
        v = float(x)
        need(math.isfinite(v), "overflow")
        return v

    return json.loads(
        data, object_pairs_hook=unique, parse_constant=bad, parse_float=real
    )


def lines(data):
    for line in data.decode("utf-8-sig").splitlines():
        fields = line.partition("#")[0].split()
        if fields:
            yield fields[0], fields[1:]


def sub(a, b):
    return [x - y for x, y in zip(a, b)]


def cross(a, b):
    return [
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    ]


def unit(v):
    s = math.hypot(*v)
    need(s > 1e-14, "degenerate geometry")
    return [a / s for a in v]


def mesh(data, link):
    pts, uv, norm, faces = [], [], [], []
    material = None

    def idx(s, arr):
        i = int(s)
        need(i and -len(arr) <= i <= len(arr), "OBJ index")
        return i - 1 if i > 0 else len(arr) + i

    for tag, arg in lines(data):
        if tag in ("v", "vt", "vn"):
            vals = numbers(list(map(float, arg)), 2 if tag == "vt" else 3)
            {"v": pts, "vt": uv, "vn": norm}[tag].append(
                unit(vals) if tag == "vn" else vals
            )
        elif tag == "mtllib":
            link(" ".join(arg))
        elif tag == "usemtl":
            material = " ".join(arg)
        elif tag == "f":
            need(len(arg) in (3, 4), "triangle or convex quad required")
            refs = []
            for ref in arg:
                parts = ref.split("/")
                need(len(parts) <= 3, "OBJ tuple")
                a, b, c = (parts + ["", ""])[:3]
                refs.append(
                    [
                        idx(a, pts),
                        idx(b, uv) if b else None,
                        idx(c, norm) if c else None,
                    ]
                )
            if len(refs) == 4:
                q = [pts[r[0]] for r in refs]
                edge = [sub(q[(i + 1) % 4], q[i]) for i in range(4)]
                directions = [unit(cross(edge[i], edge[(i + 1) % 4])) for i in range(4)]
                need(
                    all(math.dist(d, directions[0]) < 1e-6 for d in directions),
                    "nonplanar or concave quad",
                )
            for i in range(1, len(refs) - 1):
                tri = [list(refs[t]) for t in (0, i, i + 1)]
                p, q, r = [pts[t[0]] for t in tri]
                n = unit(cross(sub(q, p), sub(r, p)))
                if any(t[2] is None for t in tri):
                    for t in tri:
                        if t[2] is None:
                            t[2] = len(norm)
                    norm.append(n)
                faces.append([material, tri])
                need(len(faces) <= 250000, "mesh limit")
    need(pts and faces, "empty mesh")
    return dict(positions=pts, uv=uv, normals=norm, triangles=faces)


def materials(data, link):
    out = {}
    for tag, arg in lines(data):
        if tag == "newmtl":
            name = " ".join(arg)
            need(name and name not in out, "material name")
            m = out[name] = {}
        elif tag in ("Kd", "Ke", "Pr", "Pm", "Ns", "d"):
            need(out, "missing material")
            values = numbers(list(map(float, arg)), 3 if tag in ("Kd", "Ke") else 1)
            need(
                all(x >= 0 and (tag in ("Ns", "Ke") or x <= 1) for x in values),
                "invalid material values",
            )
            m[tag] = values
            if tag == "Ns":
                m.setdefault("Pr", [math.sqrt(2 / (values[0] + 2))])
        elif tag.startswith("map_") or tag in ("bump", "norm", "disp"):
            need(
                out and arg and not arg[0].startswith("-"),
                "unsupported texture options",
            )
            m[tag] = link(" ".join(arg))
    need(out, "empty material library")
    return out


def hierarchy(edges):
    seen = set()
    for node in edges:
        stack = set()
        while node is not None and node not in seen:
            need(node in edges and node not in stack, "invalid parent or cycle")
            stack.add(node)
            node = edges[node]
        seen.update(stack)


def gltf(data, link, binary=False):
    chunks = []
    if binary:
        need(
            len(data) >= 20
            and struct.unpack_from("<4sII", data) == (b"glTF", 2, len(data)),
            "GLB header",
        )
        pos = 12
        while pos < len(data):
            n, k = struct.unpack_from("<I4s", data, pos)
            pos += 8
            need(n % 4 == 0 and n <= len(data) - pos, "GLB length")
            chunks.append((k, data[pos : pos + n]))
            pos += n
        need([c[0] for c in chunks] in ([b"JSON"], [b"JSON", b"BIN\0"]), "GLB chunks")
        data = chunks[0][1]
    g = parse(data)
    need(g["asset"]["version"] == "2.0", "glTF version")

    def get(key, i):
        need(type(i) == int and 0 <= i < len(g.get(key, [])), key + " reference")
        return g[key][i]

    for i, b in enumerate(g.get("buffers", [])):
        if "uri" in b:
            link(b["uri"])
        else:
            need(
                i == 0
                and len(chunks) == 2
                and 0 <= len(chunks[1][1]) - b["byteLength"] <= 3,
                "missing BIN",
            )
    for b in g.get("bufferViews", []):
        start = b.get("byteOffset", 0)
        need(
            start >= 0
            and b["byteLength"] > 0
            and start + b["byteLength"] <= get("buffers", b["buffer"])["byteLength"],
            "buffer bounds",
        )
    for a in g.get("accessors", []):
        view = get("bufferViews", a["bufferView"])
        size = {5120: 1, 5121: 1, 5122: 2, 5123: 2, 5125: 4, 5126: 4}[
            a["componentType"]
        ] * {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
        stride = view.get("byteStride", size)
        offset = a.get("byteOffset", 0)
        need(
            stride >= size
            and offset >= 0
            and a["count"] > 0
            and offset + (a["count"] - 1) * stride + size <= view["byteLength"],
            "accessor bounds",
        )
    for img in g.get("images", []):
        if "uri" in img:
            link(img["uri"])
        else:
            get("bufferViews", img["bufferView"])
    for tex in g.get("textures", []):
        get("images", tex["source"])
    for mat in g.get("materials", []):
        pbr = mat.get("pbrMetallicRoughness", {})
        for k in ("roughnessFactor", "metallicFactor"):
            need(0 <= pbr.get(k, 1) <= 1, "PBR range")
        for obj in (mat, pbr):
            for k, v in obj.items():
                if k.endswith("Texture"):
                    get("textures", v["index"])
    for m in g.get("meshes", []):
        for prim in m["primitives"]:
            attrs = prim["attributes"]
            n = get("accessors", attrs["POSITION"])["count"]
            for a in attrs.values():
                need(get("accessors", a)["count"] == n, "vertex count")
            if "indices" in prim:
                get("accessors", prim["indices"])
            if "material" in prim:
                get("materials", prim["material"])
            need(("JOINTS_0" in attrs) == ("WEIGHTS_0" in attrs), "incomplete skin")
    parents = dict.fromkeys(range(len(g.get("nodes", []))))
    for i, node in enumerate(g.get("nodes", [])):
        for child in node.get("children", []):
            get("nodes", child)
            need(parents[child] is None, "multiple parents")
            parents[child] = i
        for key in ("mesh", "skin"):
            if key in node:
                get("meshes" if key == "mesh" else "skins", node[key])
        if "rotation" in node:
            need(
                abs(math.hypot(*numbers(node["rotation"], 4)) - 1) < 1e-4, "quaternion"
            )
    hierarchy(parents)
    for skin in g.get("skins", []):
        joints = skin["joints"]
        need(joints and len(joints) == len(set(joints)), "invalid joints")
        for j in joints:
            get("nodes", j)
        if "inverseBindMatrices" in skin:
            a = get("accessors", skin["inverseBindMatrices"])
            need(a["type"] == "MAT4" and a["count"] == len(joints), "bind matrices")
    for anim in g.get("animations", []):
        for ch in anim["channels"]:
            get("nodes", ch["target"]["node"])
            need(
                ch["target"]["path"] in ("translation", "rotation", "scale", "weights"),
                "animation path",
            )
            need(0 <= ch["sampler"] < len(anim["samplers"]), "sampler")
            s = anim["samplers"][ch["sampler"]]
            get("accessors", s["input"])
            get("accessors", s["output"])
    for scene in g.get("scenes", []):
        for n in scene.get("nodes", []):
            get("nodes", n)
    if "scene" in g:
        get("scenes", g["scene"])
    return dict(
        parents=parents,
        nodes=g.get("nodes", []),
        _layout=g,
        _bin=chunks[1][1] if len(chunks) > 1 else b"",
        skins=g.get("skins", []),
        animations=g.get("animations", []),
        materials=g.get("materials", []),
        scenes=g.get("scenes", []),
    )


def scene(data, link):
    g = parse(data)
    need(g["schema"] == 1, "scene schema")
    parents = {}
    for obj in g["objects"]:
        k = obj["id"]
        need(isinstance(k, str) and k and k not in parents, "object ID")
        parents[k] = obj.get("parent")
        numbers(obj.get("position", [0, 0, 0]), 3)
        if "mass" in obj:
            need(0 <= obj["mass"] <= 1e9, "mass")
        if "box" in obj:
            need(min(numbers(obj["box"], 3)) > 0, "collider")
        for tag in ("asset", "blueprint", "script", "shader", "audio", "video"):
            if tag in obj:
                obj[tag] = link(obj[tag])
        if "light" in obj:
            light = obj["light"]
            need(min(numbers(light["rgb"], 3)) >= 0 and light["lumens"] >= 0, "light")
    hierarchy(parents)
    for edge in g.get("events", []):
        need(
            edge["from"] in parents and edge["to"] in parents and edge["event"],
            "event endpoint",
        )
    if "heights" in g:
        rows = g["heights"]
        w = len(rows[0])
        need(2 <= w <= 512 and 2 <= len(rows) <= 512, "terrain dimensions")
        vertices = []
        tri = []
        for y, row in enumerate(rows):
            for x, z in enumerate(numbers(row, w)):
                a = len(vertices)
                vertices.append([x, z, y])
                if x and y:
                    tri.extend([[a - w - 1, a - 1, a], [a - w - 1, a, a - w]])
        g["terrain"] = {"vertices": vertices, "triangles": tri}
    return g


def analyze(path, link):
    ext = path.suffix.lower()
    if ext == ".wav":
        with wave.open(str(path), "rb") as w:
            n = w.getnframes()
            need(n > 0 and w.getframerate() > 0, "empty audio")
            left = n
            while left:
                size = min(left, 65536)
                need(
                    len(w.readframes(size))
                    == size * w.getnchannels() * w.getsampwidth(),
                    "short WAV",
                )
                left -= size
            return dict(frames=n, rate=w.getframerate(), channels=w.getnchannels())
    if ext not in (
        ".obj",
        ".mtl",
        ".gltf",
        ".glb",
        ".mtbscene",
        ".hlsl",
        ".hlsli",
        ".png",
    ):
        return None
    need(path.stat().st_size <= 128 << 20, "analysis limit")
    data = path.read_bytes()
    if ext == ".obj":
        return mesh(data, link)
    if ext == ".mtl":
        return materials(data, link)
    if ext in (".gltf", ".glb"):
        return gltf(data, link, ext == ".glb")
    if ext == ".mtbscene":
        return scene(data, link)
    if ext == ".png":
        need(data[:8] == b"\x89PNG\r\n\x1a\n", "PNG signature")
        i = 8
        types = []
        while i < len(data):
            n, k = struct.unpack_from(">I4s", data, i)
            end = i + 8 + n
            need(
                end + 4 <= len(data)
                and zlib.crc32(data[i + 4 : end])
                == struct.unpack_from(">I", data, end)[0],
                "PNG CRC",
            )
            types.append(k)
            i = end + 4
        w, h = struct.unpack_from(">II", data, 16)
        need(
            types[0] == b"IHDR"
            and types[-1] == b"IEND"
            and b"IDAT" in types
            and min(w, h) > 0,
            "PNG structure",
        )
        return dict(width=w, height=h)
    return dict(
        includes=[
            link(x)
            for x in re.findall(r'^\s*#\s*include\s+"([^"]+)"', data.decode(), re.M)
        ]
    )


def rebuild_tracks(info, base):
    # Structural references were checked during discovery. Decode only staged bytes.
    g = info.pop("_layout")
    embedded = info.pop("_bin")
    storage = []
    total = 0
    for b in g.get("buffers", []):
        length = b["byteLength"]
        need(type(length) == int and length > 0, "invalid buffer size")
        total += length
        need(total <= 128 << 20, "decoded buffer limit")
        if "uri" in b:
            path = base / b["uri"]
            need(path.stat().st_size == length, "external buffer length mismatch")
            storage.append(path.read_bytes())
        else:
            storage.append(embedded)
    remaining = 2000000

    def decode(index, kind):
        nonlocal remaining
        a = g["accessors"][index]
        need(
            "sparse" not in a and a["type"] == kind and a["componentType"] == 5126,
            "float channel expected",
        )
        view = g["bufferViews"][a["bufferView"]]
        data = storage[view["buffer"]]
        start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        count = a["count"]
        dim = {"SCALAR": 1, "VEC3": 3, "VEC4": 4, "MAT4": 16}[kind]
        remaining -= count * dim
        need(remaining >= 0, "track budget")
        stride = view.get("byteStride", 4 * dim)
        rows = []
        for i in range(count):
            values = struct.unpack_from("<" + "f" * dim, data, start + i * stride)
            rows.append(numbers(values, dim))
        return rows

    for skin in info["skins"]:
        if "inverseBindMatrices" in skin:
            skin["bindInverse"] = decode(skin["inverseBindMatrices"], "MAT4")
    for anim in info["animations"]:
        tracks = []
        for ch in anim["channels"]:
            path = ch["target"]["path"]
            samp = anim["samplers"][ch["sampler"]]
            mode = samp.get("interpolation", "LINEAR")
            need(mode in ("LINEAR", "STEP", "CUBICSPLINE"), "animation interpolation")
            times = [t[0] for t in decode(samp["input"], "SCALAR")]
            need(
                times[0] >= 0 and all(b > a for a, b in zip(times, times[1:])),
                "unordered keyframes",
            )
            values = decode(
                samp["output"],
                {"weights": "SCALAR", "rotation": "VEC4"}.get(path, "VEC3"),
            )
            rows = len(times) * (3 if mode == "CUBICSPLINE" else 1)
            need(
                len(values) % rows == 0 and (path == "weights" or len(values) == rows),
                "sample count",
            )
            if path == "rotation":
                keys = values[1::3] if mode == "CUBICSPLINE" else values
                need(all(abs(math.hypot(*q) - 1) < 1e-4 for q in keys), "rotation key")
            tracks.append(
                dict(
                    target=ch["target"],
                    interpolation=mode,
                    seconds=times,
                    samples=values,
                )
            )
        anim["decodedTracks"] = tracks
