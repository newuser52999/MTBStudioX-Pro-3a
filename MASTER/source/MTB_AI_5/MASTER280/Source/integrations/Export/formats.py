"""MTBStudioX resource validation, local-only FFmpeg outputs and runtime types."""

import csv, json, math, re, struct, subprocess as sp
import os, shutil
from fractions import Fraction
from typing import NamedTuple
from pathlib import Path
from package_io import name, need, regular, fresh, sha

MESH = {".obj", ".mtl", ".glb", ".gltf", ".fbx", ".stl", ".ply"}
IMAGES = {
    ".ppm",
    ".pgm",
    ".png",
    ".jpg",
    ".jpeg",
    ".tga",
    ".dds",
    ".exr",
    ".hdr",
    ".webp",
    ".ktx2",
    ".avif",
    ".bmp",
}
SOUND = {".wav", ".flac", ".ogg", ".opus", ".aac", ".mp3"}
FILM = {".avi", ".mkv", ".mp4", ".mov", ".webm"}
CONTENT = (
    MESH
    | IMAGES
    | SOUND
    | FILM
    | {".csv", ".mtbxstate", ".dxil", ".spv", ".cso", ".srt", ".vtt", ".bvh"}
)
PROFILES = ("flac", "opus", "sdr", "pq", "lossless")


def run(args, **kw):
    p = sp.run(args, capture_output=True, timeout=kw.pop("timeout", 900), **kw)
    need(
        not p.returncode, p.stderr.decode("utf8", "replace")[-1000:] or "process failed"
    )
    return p.stdout


def kind(path):
    with regular(path).open("rb") as f:
        h = f.read(64)
        if (
            len(h) == 64
            and h[:6] == b"\x7fELF\x02\x01"
            and h[18:20] == b">\x00"
            and h[16:18] in (b"\x02\x00", b"\x03\x00")
        ):
            return "linux"
        if len(h) == 64 and h[:2] == b"MZ":
            f.seek(int.from_bytes(h[60:64], "little"))
            p = f.read(26)
            if len(p) == 26 and p[:6] == b"PE\0\0d\x86" and p[24:26] == b"\x0b\x02":
                return "dll" if p[23] & 32 else "windows"
    raise ValueError("expected x64 ELF or PE32+ runtime")


def shader(p):
    with p.open("rb") as f:
        h = f.read(32)
        size = p.stat().st_size
        if p.suffix.lower() == ".spv":
            need(
                len(h) >= 20
                and h[:4] == b"\x03\x02#\x07"
                and size % 4 == 0
                and 0 < int.from_bytes(h[12:16], "little") < 2**24,
                "SPIR-V header",
            )
        else:
            need(
                len(h) == 32
                and h[:4] == b"DXBC"
                and int.from_bytes(h[24:28], "little") == size,
                "shader size",
            )
            count = int.from_bytes(h[28:32], "little")
            need(0 < count <= 4096 and 32 + 4 * count <= size, "shader table")
            for off in struct.unpack("<%dI" % count, f.read(4 * count)):
                need(32 + 4 * count <= off <= size - 8, "shader offset")
                f.seek(off + 4)
                need(
                    off + 8 + int.from_bytes(f.read(4), "little") <= size,
                    "shader chunk",
                )


def gltf(p):
    if p.suffix.lower() == ".glb":
        with p.open("rb") as f:
            magic, v, n, size, t = struct.unpack("<4sIII4s", f.read(20))
            need(
                magic == b"glTF"
                and v == 2
                and n == p.stat().st_size
                and t == b"JSON"
                and size <= 64 << 20
                and 20 + size <= n,
                "GLB bounds",
            )
            d = json.loads(f.read(size))
            if f.tell() < n:
                length, tag = struct.unpack("<I4s", f.read(8))
                need(
                    tag == b"BIN\0"
                    and length + f.tell() == n
                    and d["buffers"][0]["byteLength"] <= length,
                    "BIN bounds",
                )
    else:
        need(p.stat().st_size <= 64 << 20, "glTF budget")
        d = json.loads(p.read_bytes())
    need(d["asset"]["version"] == "2.0", "glTF version")
    for v in d.get("bufferViews", []):
        off = v.get("byteOffset", 0)
        l = v["byteLength"]
        i = v["buffer"]
        need(
            0 <= i < len(d["buffers"])
            and off >= 0
            and l > 0
            and off + l <= d["buffers"][i]["byteLength"],
            "invalid buffer view",
        )
    return [
        item["uri"]
        for item in d.get("buffers", []) + d.get("images", [])
        if "uri" in item and not item["uri"].startswith("data:")
    ]


def category(path):
    # MASTER's category.mtb is an asset descriptor, never an editor project.
    need(regular(path).stat().st_size <= 65536, "Category descriptor too large")
    lines = path.read_text(encoding="ascii").splitlines()
    need(4 <= len(lines) <= 1024 and lines[0] == "MTB_CATEGORY 1", "Category format")
    item = lines[1].split()
    need(len(item) == 4 and re.fullmatch("[a-z0-9_-]{1,48}", item[0]), "Category name")
    group, kind, seed = map(int, item[1:])
    need(0 <= group < 4 and 0 <= kind <= 13 and 0 <= seed < 2**64, "Category type")
    box = lines[2].split()
    need(len(box) == 7 and box[0] == "bounds_m", "Category bounds")
    values = list(map(float, box[1:]))
    need(
        all(map(math.isfinite, values))
        and all(x <= y for x, y in zip(values, values[3:])),
        "Invalid bounds",
    )
    controls = lines[3].split()
    need(
        len(controls) == 4
        and controls[::2] == ["interaction", "solid"]
        and 0 <= int(controls[1]) <= 5
        and controls[3] in ("0", "1"),
        "Interaction",
    )
    extras = []
    for row in lines[4:]:
        data = row.split()
        need(
            data
            and data[0] in ("frame", "point_light", "emitter", "camera", "pendulum"),
            "Unknown category property",
        )
        for x in data[1:]:
            if x in (
                "lumens",
                "kelvin",
                "range_m",
                "rate_hz",
                "lifetime_s",
                "speed_mps",
                "gravity",
                "fov_deg",
                "near_m",
                "far_m",
                "target",
                "length_m",
                "damping",
            ):
                continue
            need(math.isfinite(float(x)), "Category parameter")
        extras.append(data)
    return dict(
        schema=1,
        category=item[0],
        group=group,
        kind=kind,
        seed=str(seed),
        bounds_m=values,
        interaction=int(controls[1]),
        solid=controls[3] == "1",
        properties=extras,
    )


def validate(root, paths):
    names = set(paths)
    unique_ids = {}
    for k in sorted(names):
        p = regular(root / name(k))
        ext = p.suffix.lower()
        need(ext in CONTENT, "unsupported runtime resource " + k)
        refs = []
        if ext in {".glb", ".gltf"}:
            refs = gltf(p)
        elif ext in {".spv", ".cso", ".dxil"}:
            shader(p)
        elif ext in {".obj", ".mtl"}:
            counts = {"v": 0, "vt": 0, "vn": 0}
            with p.open(encoding="utf-8-sig") as f:
                for line in f:
                    fields = line.split("#", 1)[0].split()
                    if not fields:
                        continue
                    tag, *data = fields
                    if tag in counts:
                        need(
                            len(data) >= (2 if tag == "vt" else 3)
                            and all(math.isfinite(float(x)) for x in data),
                            "vertex data",
                        )
                        counts[tag] += 1
                    elif tag == "f":
                        need(len(data) >= 3, "face size")
                        for vertex in data:
                            indices = vertex.split("/")
                            need(indices[0] and len(indices) <= 3, "OBJ index format")
                            for index, limit in zip(indices, counts.values()):
                                if index:
                                    need(
                                        0 < abs(int(index)) <= limit, "OBJ index range"
                                    )
                    elif (
                        tag == "mtllib"
                        or tag.lower().startswith("map_")
                        or tag in ("norm", "bump", "disp")
                    ):
                        refs.append(" ".join(data))
            if ext == ".obj":
                need(counts["v"], "no vertices")
                unique_ids[k] = counts
        for ref in refs:
            need(
                (Path(k).parent / name(ref)).as_posix() in names,
                "unregistered dependency " + ref,
            )
        if p.name in ("rest-skeleton.csv", "skin-weights.csv", "character-surface.obj"):
            need(
                all(
                    (Path(k).parent / item).as_posix() in names
                    for item in (
                        "rest-skeleton.csv",
                        "skin-weights.csv",
                        "character-surface.obj",
                    )
                ),
                "incomplete rig",
            )
        if p.name == "skin-weights.csv":
            with p.with_name("rest-skeleton.csv").open() as f:
                joints = 0
                for a in csv.DictReader(f):
                    need(
                        int(a["joint"]) == joints
                        and -1 <= int(a["parent"]) < joints
                        and all(math.isfinite(float(a[t])) for t in ("tx", "ty", "tz")),
                        "joint hierarchy",
                    )
                    joints += 1
            count = 0
            with p.open() as f:
                for a in csv.DictReader(f):
                    w = [float(a["weight" + str(i)]) for i in range(4)]
                    need(
                        int(a["vertex"]) == count
                        and all(0 <= x <= 1 for x in w)
                        and abs(sum(w) - 1) < 1e-5
                        and all(
                            0 <= int(a["joint" + str(i)]) < joints for i in range(4)
                        ),
                        "invalid skin weight",
                    )
                    count += 1
            need(
                count
                == unique_ids[(Path(k).parent / "character-surface.obj").as_posix()][
                    "v"
                ],
                "vertex coverage",
            )
    return unique_ids


class MediaTools(NamedTuple):
    encode: str
    inspect: str
    builtin_filters: bool = False
    native_opus: bool = False


# Pinned FFmpeg 9.1 AMF/CPU Windows distribution. Validate both files before
# conversion so probing and decoding cannot silently select a different build.
WINDOWS_PAIR = {
    "ffmpeg.exe": "30b6c11b3376aea7dbabe393f75f9794c531f2f235e9ef114ec876b749332e59",
    "ffprobe.exe": "362af2ddbd0d81932519d93520f4163f1a37edf108a08f4507adb78883eb7503",
}


def bundled_tools(folder):
    folder = folder.absolute()
    paths = []
    for filename, digest in WINDOWS_PAIR.items():
        path = folder / filename
        need(sha(path) == digest, "unexpected media binary " + filename)
        paths.append(str(path))
    # This pair was built without libzimg and libopus.
    return MediaTools(*paths, builtin_filters=True, native_opus=True)


def media_tools(binary):
    if os.name != "nt":
        return MediaTools("ffmpeg", "ffprobe")
    folder = binary / "media"
    if os.path.lexists(folder):
        return bundled_tools(folder)
    # An installed kit must never silently switch to a PATH encoder.
    need(
        not (binary.parent.parent / "Open-Studio.cmd").exists(),
        "Missing packaged media directory",
    )
    # Standalone developer installations may have an external CPU build.
    exe = shutil.which("ffmpeg.exe")
    need(exe, "missing Windows media tools")
    pair = [Path(exe).absolute(), Path(exe).absolute().with_name("ffprobe.exe")]
    encoder = b""
    for member in pair:
        config = run([regular(member), "-version"]).lower()
        need(
            b"configuration:" in config
            and not re.search(
                rb"--enable-(cuda|cuvid|nvenc|nvdec|ffnvcodec|libnpp|libvmaf-cuda)",
                config,
            ),
            "unsupported Windows media configuration",
        )
        if member == pair[0]:
            encoder = config
    return MediaTools(
        *map(str, pair),
        b"--enable-libzimg" not in encoder,
        b"--enable-libopus" not in encoder,
    )


def native_filters(rgb, matrix, full, transfer, pq):
    """CPU-only conversion when the packaged FFmpeg has no zscale."""

    def lut(expr):
        return "lutrgb=" + ":".join(f"{c}='{expr}'" for c in "rgb")

    src = "full" if full or rgb else "limited"
    coeff = {"bt470bg": "bt601", "smpte170m": "bt601"}.get(matrix, "bt709")
    if not rgb and not pq and transfer == "709" and coeff == "bt709":
        return [
            f"scale=in_range={src}:out_range=limited:in_color_matrix=bt709:out_color_matrix=bt709",
            "format=yuv420p",
        ]
    filters = [
        f"scale=in_range={src}:out_range=full"
        + ("" if rgb else f":in_color_matrix={coeff}"),
        "format=gbrp16le",
    ]
    x = "val/maxval"
    if transfer == "iec61966-2-1":
        linear = f"if(lte({x},0.04045),{x}/12.92,pow(({x}+0.055)/1.055,2.4))"
    else:
        linear = f"pow({x},2.4)"
    if pq:
        # Rec.709 -> Rec.2020 in linear RGB. SDR reference white is 100 cd/m².
        filters += [
            lut(f"maxval*({linear})"),
            "colorchannelmixer=0.627404:0.329283:0.043313:0:"
            "0.069097:0.919540:0.011363:0:0.016391:0.088013:0.895596",
        ]
        power = f"pow(({x})/100,2610/16384)"
        code = f"pow((3424/4096+(2413/128)*{power})/" f"(1+(2392/128)*{power}),2523/32)"
        filters.append(lut(f"maxval*({code})"))
    elif transfer == "iec61966-2-1":
        filters.append(lut(f"maxval*pow(({linear}),1/2.4)"))
    out = "bt2020" if pq else "bt709"
    return filters + [
        f"scale=in_range=full:out_range=limited:out_color_matrix={out}",
        "format=yuv420p10le" if pq else "format=yuv420p",
    ]


def probe(p, tools=None):
    tools = tools or media_tools(Path.cwd())
    return json.loads(
        run(
            [
                tools.inspect,
                "-v",
                "error",
                "-protocol_whitelist",
                "file,pipe",
                "-show_streams",
                "-of",
                "json",
                p,
            ]
        )
    )["streams"]


def aac_samples(path, stream):
    """Limit decoded AAC to the declared audio track, independent of video length."""
    if (
        path.suffix.lower() not in (".mp4", ".mov")
        or not stream
        or stream.get("codec_name") != "aac"
    ):
        return None
    try:
        rate = int(stream["sample_rate"])
        ticks = int(stream["duration_ts"])
        unit = Fraction(stream["time_base"])
    except (KeyError, TypeError, ValueError, ZeroDivisionError):
        return None
    # Raw AAC packet counts include encoder padding. Only trust an exact
    # audio-sample time base, never a rounded movie or video duration.
    if rate <= 0 or unit * rate != 1 or not 0 < ticks < 2**63:
        return None
    return rate, ticks


def convert(p, dest, profile, size=None, frames=None, precommit=None, tools=None):
    tools = tools or media_tools(Path.cwd())
    need(
        profile in PROFILES and p.suffix.lower() in SOUND | FILM | IMAGES, "media type"
    )
    expected = {
        "flac": ".flac",
        "opus": ".opus",
        "sdr": ".mp4",
        "pq": ".mkv",
        "lossless": ".mkv",
    }[profile]
    need(dest.suffix.lower() == expected, "expected " + expected)
    src = sha(p)
    cmd = [
        tools.encode,
        "-v",
        "error",
        "-xerror",
        "-nostdin",
        "-threads",
        "1",
        "-filter_threads",
        "1",
        "-protocol_whitelist",
        "file,pipe",
        "-i",
        p,
        "-map_metadata",
        "-1",
        "-map_chapters",
        "-1",
    ]
    info = probe(p, tools)
    track = next((s for s in info if s["codec_type"] == "audio"), None)
    limit = aac_samples(p, track)
    if limit:
        rate, samples = limit
        cmd += ["-af", f"atrim=end_sample={samples}"]
        if profile == "sdr":
            cmd += ["-movie_timescale", str(rate)]
    audio = profile in ("flac", "opus")
    if audio:
        need(not size and not frames, "unexpected video options")
        cmd += ["-map", "0:a:0", "-c:a"]
        if profile == "opus" and tools.native_opus:
            need(
                track and track["channels"] in (1, 2),
                "native Opus requires mono or stereo",
            )
            cmd += ["opus", "-strict", "experimental", "-ar", "48000"]
        else:
            cmd.append("flac" if profile == "flac" else "libopus")
    else:
        cmd += [
            "-map",
            "0:v:0",
            "-map",
            "0:a:0?",
            "-c:a",
            "aac" if profile == "sdr" else "flac",
        ]
        filters = []
        if size:
            w, h = size
            need(
                2 <= w <= 7680 and 2 <= h <= 4320 and w % 2 == h % 2 == 0, "resolution"
            )
            filters += [
                f"scale={w}:{h}:force_original_aspect_ratio=decrease:force_divisible_by=2:flags=lanczos",
                f"pad={w}:{h}:(ow-iw)/2:(oh-ih)/2",
                "setsar=1",
            ]
        stream = next((s for s in info if s["codec_type"] == "video"), None)
        need(stream, "missing video stream")
        if profile != "lossless":
            need(
                stream.get("color_transfer", "bt709")
                in ("bt709", "iec61966-2-1", "unknown")
                and stream.get("color_primaries", "bt709") in ("bt709", "unknown"),
                "requires Rec.709 or sRGB source",
            )
            rgb = stream["pix_fmt"].startswith(("rgb", "bgr", "gbr", "rgba"))
            transfer = (
                "iec61966-2-1"
                if stream.get("color_transfer") == "iec61966-2-1"
                or (rgb and "color_transfer" not in stream)
                else "709"
            )
            input_color = (
                "matrixin=gbr:rangein=full"
                if rgb
                else "matrixin="
                + {"smpte170m": "170m", "bt470bg": "470bg", "bt709": "709"}.get(
                    stream.get("color_space"), "709"
                )
                + ":rangein="
                + ("full" if stream.get("color_range") == "pc" else "limited")
            )
            if tools.builtin_filters:
                filters += native_filters(
                    rgb,
                    stream.get("color_space"),
                    stream.get("color_range") == "pc",
                    transfer,
                    profile == "pq",
                )
                filters.append(
                    "setparams=range=limited:color_primaries=bt2020:color_trc=smpte2084:colorspace=bt2020nc"
                    if profile == "pq"
                    else "setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709"
                )
            elif rgb:
                filters += ["format=gbrp"]
            color = (
                "zscale="
                + input_color
                + ":primariesin=709:transferin="
                + transfer
                + ":range=limited:"
            )
            if profile == "pq":
                if not tools.builtin_filters:
                    filters += [
                        color
                        + "matrix=2020_ncl:primaries=2020:transfer=smpte2084:npl=100",
                        "format=yuv420p10le",
                    ]
                cmd += [
                    "-c:v",
                    "ffv1",
                    "-level",
                    "3",
                    "-color_primaries",
                    "bt2020",
                    "-color_trc",
                    "smpte2084",
                    "-colorspace",
                    "bt2020nc",
                ]
            else:
                if not tools.builtin_filters:
                    filters += [
                        color + "matrix=709:primaries=709:transfer=709",
                        "format=yuv420p",
                    ]
                cmd += [
                    "-c:v",
                    "libx264",
                    "-preset",
                    "veryfast",
                    "-crf",
                    "17",
                    "-movflags",
                    "+faststart",
                    "-color_primaries",
                    "bt709",
                    "-color_trc",
                    "bt709",
                    "-colorspace",
                    "bt709",
                ]
        else:
            cmd += ["-c:v", "ffv1"]
        if frames is not None:
            need(type(frames) is int and 0 < frames <= 1000000, "frame count")
            rate = stream.get("avg_frame_rate", "")
            # A frame-count stop can terminate the encoder before its final
            # audio packet. For CFR previews trim video and give both streams
            # the same rational endpoint. Keep frame counting for VFR inputs.
            if (
                any(s["codec_type"] == "audio" for s in info)
                and rate == stream.get("r_frame_rate")
                and re.fullmatch(r"[1-9][0-9]*/[1-9][0-9]*", rate)
            ):
                start = Fraction(stream.get("start_time", "0"))
                origin = min(Fraction(s.get("start_time", "0")) for s in info)
                end = start - origin + frames / Fraction(rate)
                filters.append(f"trim=end_frame={frames}")
                cmd += ["-t", f"{float(end):.9f}"]
                if profile == "sdr" and not limit:
                    cmd += ["-movie_timescale", "48000"]
            else:
                cmd += ["-frames:v", str(frames)]
        if filters:
            cmd += ["-vf", ",".join(filters)]
    with fresh(dest) as out:
        tmp = out.with_suffix(expected)
        run(cmd + ["-threads", "1", tmp], timeout=7200)
        streams = probe(tmp, tools)
        s = streams[0]
        need(
            s["codec_name"]
            == {
                "opus": "opus",
                "flac": "flac",
                "lossless": "ffv1",
                "pq": "ffv1",
                "sdr": "h264",
            }[profile],
            "codec",
        )
        if size:
            need([s["width"], s["height"]] == list(size), "resolution mismatch")
        if profile in ("pq", "sdr"):
            need(
                s.get("color_transfer")
                == ("smpte2084" if profile == "pq" else "bt709"),
                "colour metadata",
            )
        run(
            [
                tools.encode,
                "-nostdin",
                "-v",
                "error",
                "-xerror",
                "-threads",
                "1",
                "-i",
                tmp,
                "-map",
                "0",
                "-f",
                "null",
                "-",
            ],
            timeout=7200,
        )
        need(src == sha(p), "source changed")
        if precommit:
            precommit()
        tmp.rename(out)
    return s
