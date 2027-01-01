"""Typed component operations. No script execution or provider-supplied paths."""

import io, math, struct, json, wave
from resources import need, numbers, parse, unit, sub


def index(a, i):
    need(type(i) == int and 0 <= i < len(a), "selection index")
    return a[i]


def scalar(v, low, high):
    need(type(v) in (float, int) and math.isfinite(v) and low <= v <= high, "range")
    return v


def mask(a, ids):
    need(type(ids) == list and ids and len(ids) == len(set(ids)), "mask")
    for i in ids:
        index(a, i)
    return ids


def add(a, b):
    return [x + y for x, y in zip(a, b)]


def scale(v, s):
    return [s * x for x in v]


def ik(origin, goal, pole, a, b):
    vec = sub(goal, origin)
    r = math.hypot(*vec)
    need(a > 0 and b > 0 and abs(a - b) <= r <= a + b and r > 1e-9, "unreachable chain")
    axis = unit(vec)
    p = sub(pole, origin)
    bend = unit(sub(p, scale(axis, sum(x * y for x, y in zip(p, axis)))))
    x = (r * r + a * a - b * b) / (2 * r)
    return add(
        origin, add(scale(axis, x), scale(bend, math.sqrt(max(0, a * a - x * x))))
    )


def textmesh(data, op, sel, val):
    rows = data.decode().splitlines(keepends=True)
    tags = {
        "shift": "v",
        "scale": "v",
        "uv": "vt",
        "flip": "f",
        "color": "Kd",
        "roughness": "Pr",
        "metallic": "Pm",
    }
    tag = tags[op]
    found = [i for i, row in enumerate(rows) if row.split()[:1] == [tag]]
    for ix in mask(found, sel):
        i = found[ix]
        body, mark, comment = rows[i].rstrip("\r\n").partition("#")
        tail = rows[i][len(rows[i].rstrip("\r\n")) :]
        args = body.split()[1:]
        if op == "flip":
            need(
                val is True
                and all(len(x.split("/")) < 3 or not x.split("/")[2] for x in args),
                "flip requires generated normals",
            )
            args.reverse()
        else:
            old = list(map(float, args))
            if op in ("shift", "uv"):
                out = add(old, numbers(val, 2 if op == "uv" else 3))
            elif op == "scale":
                out = scale(old, scalar(val, 1e-8, 1e6))
            elif op == "color":
                out = [scalar(v, 0, 1) for v in numbers(val, 3)]
            else:
                out = [scalar(val, 0, 1)]
            args = [format(v, ".17g") for v in out]
        rows[i] = tag + " " + " ".join(args) + (" #" + comment if mark else "") + tail
    return "".join(rows).encode()


def transform(name, data, op, sel, val):
    ext = name.lower().rsplit(".", 1)[-1]
    if op == "replace":
        need(
            sel == "whole" and isinstance(val, bytes) and 0 < len(val) <= 64 << 20,
            "replacement",
        )
        return val
    if ext in ("obj", "mtl"):
        need(
            op
            in (
                ("shift", "scale", "uv", "flip")
                if ext == "obj"
                else ("color", "roughness", "metallic")
            ),
            "mesh operation",
        )
        return textmesh(data, op, sel, val)
    if ext=="png" and op=="paint":return paint_png(data,sel,val)
    if ext == "wav":
        need(op == "gain" and len(sel) == 2, "audio selection")
        gain = scalar(val, 0, 16)
        with wave.open(io.BytesIO(data), "rb") as f:
            a, b = sel
            need(
                type(a) == type(b) == int
                and 0 <= a < b <= f.getnframes()
                and f.getsampwidth() == 2
                and data[36:40] == b"data"
                and len(data) == 44 + f.getnframes() * 2 * f.getnchannels(),
                "canonical PCM16 only",
            )
            out = bytearray(data)
            for i in range(a * f.getnchannels(), b * f.getnchannels()):
                x = struct.unpack_from("<h", data, 44 + 2 * i)[0]
                struct.pack_into(
                    "<h", out, 44 + 2 * i, max(-32768, min(32767, round(x * gain)))
                )
            return bytes(out)
    need(ext in ("mtbscene", "gltf"), "unsupported component format")
    g = parse(data)
    if ext == "mtbscene":
        if op == "height":
            for y, x in sel:
                row = index(g["heights"], y)
                index(row, x)
                row[x] = scalar(val, -1e6, 1e6)
        elif op == "event":
            need(isinstance(val, str) and val and len(val) <= 128, "event label")
            index(g["events"], sel)["event"] = val
        else:
            obj = next((o for o in g["objects"] if o["id"] == sel), None)
            need(obj is not None, "unknown object")
            if op == "light":
                obj["light"]["lumens"] = scalar(val, 0, 1e9)
            elif op == "mass":
                obj["mass"] = scalar(val, 0, 1e9)
            elif op == "box":
                obj["box"] = [scalar(x, 1e-7, 1e6) for x in numbers(val, 3)]
            elif op == "position":
                obj["position"] = numbers(val, 3)
            else:
                raise ValueError("object operation")
    elif op in ("baseColorFactor", "roughnessFactor", "metallicFactor"):
        m = index(g["materials"], sel).setdefault("pbrMetallicRoughness", {})
        m[op] = (
            [scalar(x, 0, 1) for x in numbers(val, 4)]
            if op == "baseColorFactor"
            else scalar(val, 0, 1)
        )
    elif op == "ik":
        root, joint, tip = [index(g["nodes"], i) for i in sel]
        need(
            sel[1] in root.get("children", [])
            and sel[2] in joint.get("children", [])
            and len(set(sel)) == 3,
            "chain",
        )
        need(
            all(
                not set(o).intersection({"rotation", "matrix", "scale"})
                for o in (root, joint, tip)
            ),
            "translation-only chain",
        )
        goal, pole = [numbers(v, 3) for v in val]
        elbow = ik(
            [0, 0, 0],
            goal,
            pole,
            math.hypot(*joint["translation"]),
            math.hypot(*tip["translation"]),
        )
        joint["translation"] = elbow
        tip["translation"] = sub(goal, elbow)
    elif op == "interpolation":
        a, s = sel
        target = index(index(g["animations"], a)["samplers"], s)
        need(
            val in ("STEP", "LINEAR")
            and target.get("interpolation", "LINEAR") in ("STEP", "LINEAR"),
            "interpolation",
        )
        target["interpolation"] = val
    elif op == "morph":
        node, slot = sel
        obj = index(g["nodes"], node)
        mesh = index(g["meshes"], obj["mesh"])
        need(
            all(
                len(p.get("targets", [])) == len(obj["weights"])
                for p in mesh["primitives"]
            ),
            "morph targets",
        )
        index(obj["weights"], slot)
        obj["weights"][slot] = scalar(val, 0, 1)
    else:
        node = index(g["nodes"], sel)
        need(
            "matrix" not in node and op in ("translation", "rotation", "node_scale"),
            "TRS only",
        )
        if op == "rotation":
            val = unit(numbers(val, 4))
        else:
            numbers(val, 3)
        if op == "node_scale":
            need(min(val) > 0, "positive scale")
        node["scale" if op == "node_scale" else op] = val
    need(g != parse(data), "no change")
    return json.dumps(
        g, ensure_ascii=False, allow_nan=False, separators=(",", ":")
    ).encode()


def session_command(op, i, v):
    need(type(i) == int and 0 <= i < 2**64, "session ID")
    if op in ("dialogue", "scene_name"):
        need(type(v) == str and v and not any(ord(c) < 32 for c in v), "text")
        args = json.dumps(v, ensure_ascii=False)
    elif op in ("camera", "layer", "bone"):
        numbers(v, 4 if op == "bone" else 3)
        if op == "bone":
            need(type(v[0]) == int and v[0] >= 0, "bone index")
        args = " ".join(map(str, v))
    else:
        need(
            op in ("clip_trim", "scene_trim", "clip_move", "scene_move"),
            "session operation",
        )
        numbers(v, 2 if op.endswith("trim") else 1)
        need(all(type(x) == int and 0 <= x < 86400000 for x in v), "time")
        args = " ".join(map(str, v))
    return f"{op} {i} {args}"

def paint_png(data,rect,color):
    """Lossless RGB(A) patch. Reconstruct source scanlines before editing filters."""
    import zlib
    w,h,depth,kind,compression,filter_mode,interlace=struct.unpack_from('>IIBBBBB',data,16)
    need(depth==8 and kind in (2,6) and not (compression or filter_mode or interlace),'RGB or RGBA PNG required')
    channels=3 if kind==2 else 4
    x,y,width,height=rect
    need(all(type(t)==int for t in rect) and 0<=x<x+width<=w and 0<=y<y+height<=h,'texture mask')
    need(len(color)==channels and all(type(t)==int and 0<=t<=255 for t in color),'pixel format')
    stride=w*channels+1
    size=stride*h
    need(size<=64<<20,'decoded texture limit')
    pos=8; payload=bytearray();chunks=[]
    while pos<len(data):
        count,key=struct.unpack_from('>I4s',data,pos)
        end=pos+12+count
        need(end<=len(data) and key not in (b'acTL',b'fdAT',b'fcTL'),'PNG chunk')
        if key==b'IDAT':
            if not payload:chunks.append(None)
            payload.extend(data[pos+8:end-4])
        else:chunks.append(data[pos:end])
        pos=end
    decoder=zlib.decompressobj()
    pixels=bytearray(decoder.decompress(payload,size+1))
    need(len(pixels)==size and decoder.eof and not decoder.unused_data,'texture size')
    for row in range(h):
        base=row*stride; method=pixels[base];pixels[base]=0
        need(method<=4,'PNG filter')
        if not method:continue
        for i in range(base+1,base+stride):
            left=pixels[i-channels] if i>base+channels else 0
            up=pixels[i-stride] if row else 0
            ul=pixels[i-stride-channels] if row and i>base+channels else 0
            if method==4:
                predicted=left+up-ul
                adjust=min((left,up,ul),key=lambda v:abs(v-predicted))
            else:adjust=(0,left,up,(left+up)//2)[method]
            pixels[i]=(pixels[i]+adjust)&255
    patch=bytes(color)*width
    changed=False
    for row in range(y,y+height):
        i=row*stride+1+x*channels
        changed|=pixels[i:i+len(patch)]!=patch
        pixels[i:i+len(patch)]=patch
    need(changed,'unchanged pixels')
    packed=b'IDAT'+zlib.compress(pixels)
    block=struct.pack('>I',len(packed)-4)+packed+struct.pack('>I',zlib.crc32(packed))
    return data[:8]+b''.join(block if c is None else c for c in chunks)
