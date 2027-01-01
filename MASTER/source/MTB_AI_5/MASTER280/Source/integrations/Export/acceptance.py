"""100 numbered Linux acceptance checks on one cumulative build. Each fails closed."""

import json, shutil, sys, tempfile, zipfile, struct, os
from pathlib import Path
from package_io import Package, unique, name, verify, install, sha, encoded, fresh, need
from formats import probe, kind, validate, run, shader
from export import Project, route, launch, ROUTES, STUDIOS, MODES, ADAPTERS
from fixtures import fixture


def test(b, t):
    tool = b / "mtb_export"
    player = b / "mtb_player"
    f = fixture(tool, t)
    src = f.parent
    p = Project(tool, f)
    d = p.d
    before = {x: sha(x) for x in src.rglob("*") if x.is_file()}
    cases = {}

    def check(i, label, condition):
        need(condition and i not in cases, f"V{i} failed {label}")
        cases[i] = label
        print(f"V{i:03} PASS {label}", flush=True)

    def reject(i, label, fn, contains=""):
        try:
            fn()
        except (OSError, ValueError, zipfile.BadZipFile) as ex:
            if contains and contains not in str(ex):
                raise
            check(i, label, True)
            return
        raise AssertionError(f"V{i} accepted {label}")

    def edit(k, op, action):
        path = src / k
        orig = path.read_bytes()
        try:
            op(path, orig)
            action()
        finally:
            path.write_bytes(orig)

    def partial(i, label, k, old, new):
        edit(
            k,
            lambda a, v: a.write_bytes(v.replace(old, new)),
            lambda: reject(i, label, lambda: validate(src, keys)),
        )

    keys = {a[1] for a in d["assets"]}
    check(1, "V40 V9 manifest intake", f.read_bytes().startswith(b"MTBHYBRID 9\n"))
    check(
        2,
        "V50 native publish retained resource bytes",
        all(sha(t / "base" / k) == sha(src / k) for k in keys),
    )
    check(3, "V80 sealed edit graph read", d["sealed"] and len(d["nodes"]) == 63)
    check(4, "V70 bound three MTBX states", d["physics"] == 3)
    check(
        5,
        "unregistered profile and code stay outside inventory",
        set(p.pins).isdisjoint({"AI/weights.bin", "source.cpp", "learning.jsonl"}),
    )

    def invalid(i, v):
        a = t / f"bad{v}.mtb"
        a.write_bytes(
            f.read_bytes().replace(b"MTBHYBRID 9", b"MTBHYBRID " + str(v).encode())
        )
        reject(
            i, f"reject project version {v}", lambda: Project(tool, a), "V9 required"
        )

    invalid(6, 8)
    invalid(7, 10)
    reject(
        8,
        "truncated V9 rejected",
        lambda: edit(
            f.name, lambda a, v: a.write_bytes(v[:64]), lambda: Project(tool, f)
        ),
    )
    reject(9, "nonportable reserved name", lambda: name("Data/AUX.txt"))
    reject(10, "case alias rejected", lambda: unique(["Data/A", "data/a"]))
    edit(
        "normal.ppm",
        lambda a, v: a.unlink(),
        lambda: reject(11, "missing sealed resource", lambda: Project(tool, f)),
    )
    edit(
        "MTBX1.mtbxstate",
        lambda a, v: a.write_bytes(v[:-1] + bytes([v[-1] ^ 1])),
        lambda: reject(12, "changed checkpoint", lambda: Project(tool, f)),
    )
    reject(13, "relative root escape", lambda: unique(["data/../profile"]))
    reject(
        14,
        "missing texture registration",
        lambda: validate(src, keys - {"normal.ppm"}),
        "dependency",
    )
    edit(
        "asset.obj",
        lambda a, v: a.write_bytes(v + b" "),
        lambda: reject(
            15, "changed after preflight", lambda: p.build("assets"), "changed source"
        ),
    )
    e = t / "editable.zip"
    ed = p.publish(e, mode="editable")
    check(16, "editable readback through native V70", ed["reopened"])
    dest = t / "Renamed Æ"
    m = install(e, dest)
    opened = Project(tool, dest / m["entry"])
    check(17, "Unicode relocation retains graph and dialogue", opened.d == d)
    check(
        18,
        "editor companion retained",
        sha(dest / "Project/Project.mtb.editor.json")
        == sha(src / "Project.mtb.editor.json"),
    )
    check(
        19,
        "licence notices retained",
        sha(dest / "Project/Notices.txt") == sha(src / "Notices.txt"),
    )
    check(
        20,
        "all V9 project bytes identical",
        all(sha(dest / "Project" / k) == h for k, h in p.pins.items()),
    )
    g = t / "play.zip"
    args = dict(mode="game", target="linux", player=player)
    out = p.publish(g, **args)
    info = out["launch"]
    print("Runtime", info, flush=True)
    check(21, "standalone rendered 60 SDL frames", info.startswith("frames=60 "))
    check(22, "saved 28 terrain objects loaded", "objects=28 " in info)
    check(23, "scripted platformer movement", float(info.split("dx=")[1]) > 100)
    empty = Project(tool, t / "base/Project.mtb")
    reject(24, "no implicit replacement level", lambda: empty.build(**args), "playable")
    installed = t / "Play"
    meta = install(g, installed, out["sha256"])
    exe = installed / meta["entry"]
    data = installed / "Data"
    check(
        25,
        "native player launch permissions",
        os.access(exe, os.X_OK) and sha(exe) == sha(player),
    )
    check(26, "Linux x64 executable header", kind(exe) == "linux")
    reject(
        27,
        "foreign runtime rejected",
        lambda: p.build("game", "windows", player=player),
        "mismatch",
    )
    reject(28, "non-executable player rejected", lambda: kind(f))
    check(
        29,
        "no editor or GPU runtime link",
        not any(
            x in run(["ldd", player]).lower() for x in (b"not found", b"cuda", b"qt6")
        ),
    )
    reject(
        30, "Windows DLL on Linux blocked", lambda: p.build(**args, sdl=f), "no Windows"
    )
    cat = json.loads((data / "catalog.json").read_bytes())
    n = {a["kind"]: a for a in cat["nodes"]}
    paths = {a["file"] for a in cat["assets"]}
    check(
        31,
        "character package contains vertex and binding files",
        all(
            "Assets/" + k in paths
            for k in ("character-surface.obj", "skin-weights.csv", "rest-skeleton.csv")
        ),
    )
    partial(32, "cyclic skeleton blocked", "rest-skeleton.csv", b"arm,0", b"arm,1")
    partial(33, "non-unit weight sum rejected", "skin-weights.csv", b"0.75", b"0.15")
    partial(34, "invalid skin joint blocked", "skin-weights.csv", b"1,0.25", b"9,0.25")
    check(
        35,
        "face morph hair cloth and accessory parameters retained",
        all(n[i]["values"] for i in range(21, 31)),
    )
    check(36, "UV count retained", validate(src, keys)["asset.obj"]["vt"] == 3)
    partial(37, "UV reference outside table", "asset.obj", b"3/3", b"3/9")
    reject(
        38,
        "missing material library",
        lambda: validate(src, keys - {"asset.mtl"}),
        "dependency",
    )
    check(
        39,
        "three LODs remain distinct",
        len({sha(data / f"Assets/shape-lod{i}.obj") for i in range(3)}) == 3,
    )
    partial(40, "invalid geometry rejected", "asset.obj", b"v 0", b"v nan")
    check(
        41,
        "serialized collision stage roundtrip",
        (data / "level.stage").read_text() == d["stage"],
    )
    check(
        42,
        "terrain and deformation records retained",
        n[16]["values"][:2] == [4096, 4096] and len(n[17]["values"]) == 5,
    )
    check(
        43,
        "stage and navigation mesh grouped",
        {"Assets/navigation.obj", "Assets/stage.ppm"} <= paths,
    )
    check(
        44,
        "weather water vegetation retained",
        all(n[i]["values"] for i in (18, 19, 20)),
    )
    check(
        45,
        "transform hierarchy retains skeleton and accessories",
        n[22]["parent"] == "12" and n[29]["parent"] == "22",
    )
    check(46, "three MTBX runtimes advanced", "worlds=3" in info)
    check(47, "constraint tolerance preserved", n[48]["values"][1] == 1e-13)
    check(
        48,
        "logic and behaviour cycle intact",
        n[51]["links"] == ["53"] and n[53]["links"] == ["51"],
    )
    check(49, "ninth internal input slot retained", n[52]["values"][0] == 8)
    check(50, "survival human cap data retained", n[55]["values"] == [1, 1, 2])
    check(
        51,
        "camera and lighting settings present",
        all(n[i]["values"] for i in range(41, 46)),
    )
    fake = t / "bad.dxil"
    fake.write_bytes(b"DXBC" + bytes(28))
    reject(52, "inconsistent shader container length", lambda: shader(fake))
    fake = t / "bad.spv"
    fake.write_bytes(bytes(20))
    reject(53, "invalid SPIR-V header", lambda: shader(fake))

    def media(profile, ext, resource="clip.avi", **kwargs):
        path = t / (profile + ext)
        s = p.media(resource, path, profile, **kwargs)
        return s, path

    sdr, mp4 = media("sdr", ".mp4", size=(320, 180))
    check(
        54,
        "SDR encode and decode Rec.709",
        sdr["color_space"] == "bt709" and sdr["width"] == 320,
    )
    pq, mkv = media("pq", ".mkv", size=(384, 216))
    check(
        55,
        "10-bit Rec.2020 PQ encode and decode",
        pq["color_transfer"] == "smpte2084"
        and pq["color_primaries"] == "bt2020"
        and pq["pix_fmt"] == "yuv420p10le",
    )
    flac, fl = media("flac", ".flac", "silence.wav")

    def pcm(file):
        return run(["ffmpeg", "-v", "error", "-i", file, "-f", "s16le", "-"])

    check(
        56,
        "FLAC decoded PCM identical",
        pcm(fl) == pcm(src / "silence.wav") and flac["channels"] == 2,
    )
    opus, op = media("opus", ".opus", "silence.wav")
    check(
        57,
        "Opus stereo 48 kHz decode",
        opus["sample_rate"] == "48000"
        and opus["channels"] == 2
        and len(pcm(op)) == 192000,
    )
    check(
        58,
        "WebVTT dialogue interval and text",
        "00:00:00.500 --> 00:00:01.950\nGate open."
        in (data / "Dialogue/en.vtt").read_text(),
    )
    check(
        59,
        "spatial attenuation and mixer balance",
        n[59]["values"][-1] == 50 and n[60]["values"][1] < 0,
    )
    reject(
        60,
        "unregistered audio blocked",
        lambda: p.media("other.wav", t / "other.flac", "flac"),
        "unregistered",
    )
    loss, ff = media("lossless", ".mkv")

    def rgb(file):
        return run(
            [
                "ffmpeg",
                "-v",
                "error",
                "-threads",
                "1",
                "-filter_threads",
                "1",
                "-i",
                file,
                "-pix_fmt",
                "rgb24",
                "-threads",
                "1",
                "-f",
                "rawvideo",
                "-",
            ]
        )

    check(
        61,
        "FFV1 all RGB frames identical",
        rgb(ff) == rgb(src / "clip.avi") and len(rgb(ff)) == 64 * 48 * 3 * 12,
    )
    check(
        62, "animation IK blending retained", all(n[i]["values"] for i in range(36, 41))
    )
    check(63, "fractional frame rate retained", n[61]["values"][2:] == [30000, 1001])
    check(
        64,
        "negative sync offset and transition retained",
        n[64]["values"][0] == -1024 and n[65]["values"][0] == 24,
    )
    reject(
        65,
        "oversize frame rejection",
        lambda: p.media("clip.avi", t / "bad.mp4", "sdr", (9000, 5000)),
        "resolution",
    )
    for i, mode in enumerate(MODES):
        check(
            66 + i,
            mode + " route preserved",
            any(a["route"] and a["route"][2] == mode for a in cat["assets"]),
        )
    check(
        69,
        "knowledge and provenance fingerprints stay private",
        68 not in n
        and 70 not in n
        and b"b" * 64 not in (data / "catalog.json").read_bytes(),
    )
    model = t / "test.onnx"
    model.write_bytes(b"unapproved")
    reject(
        70,
        "inference model with stale pin rejected",
        lambda: p.build("assets", model=(model, "0" * 64, src / "Notices.txt")),
        "changed input",
    )
    for i, studio in enumerate(STUDIOS):
        part = p.build("assets", selection="studio-" + studio)
        view = json.loads(part.data["Data/catalog.json"])
        check(
            71 + i,
            studio + " selection",
            bool(view["assets"])
            and (
                all(a["route"][0] == studio for a in view["assets"])
                if i < 4
                else {a["kind"] for a in view["nodes"]} == {11, 46, 47, 48, 49, 50}
                and len(view["assets"]) == 6
            ),
        )
    check(
        76,
        "all eight generator routes represented",
        {a["route"][1] for a in cat["assets"] if a["route"]} == set(ROUTES),
    )
    reject(77, "Windows x64 PE gate rejects truncated image", lambda: kind(fake))
    check(
        78,
        "Steam Linux launch layout only",
        b"MTBPlayer"
        in p.build("game", "steam-linux", player=player).data["steam/launch.vdf"],
    )
    check(
        79,
        "Steam Deck layout only",
        b"linux"
        in p.build("game", "steam-deck", player=player).data["steam/launch.vdf"],
    )
    reject(
        80,
        "no unsupported signed app claim",
        lambda: p.build("game", "android", player=player),
        "target",
    )
    for i, target in enumerate(("android", "xbox", "playstation", "switch", "switch2")):
        part = p.build("handoff", target)
        fn = t / (target + ".zip")
        part.publish(fn)
        md = verify(fn)
        check(
            81 + i,
            target + " unsigned content staging only",
            md["requiresSDK"]
            and not md["signed"]
            and not md["entry"]
            and ADAPTERS[target] + "/level.stage" in md["files"],
        )
    check(
        86,
        "ZIP compression reduces payload",
        out["bytes"] < sum(x[0] for x in meta["files"].values()),
    )
    again = p.build(**args)
    other = t / "other.zip"
    repeat = again.publish(other, installed)
    check(87, "deterministic ZIP output", repeat["sha256"] == out["sha256"])
    check(
        88,
        "all matching files reused from prior install",
        repeat["reused"] == len(meta["files"]),
    )
    again.add("Patch.txt", b"revision two")
    delta = again.publish(t / "delta.zip", installed)
    check(
        89,
        "incremental addition reuses old files",
        delta["reused"] == len(meta["files"])
        and delta["entries"] == len(meta["files"]) + 1,
    )
    reject(90, "duplicate key blocked", lambda: again.add("Patch.txt", b"new"))
    reject(
        91,
        "no overwrite or merge into existing installation",
        lambda: install(g, installed),
        "exists",
    )
    reject(
        92,
        "incorrect external SHA blocks install",
        lambda: install(g, t / "bad", "f" * 64),
        "digest",
    )
    check(
        93,
        "no source project profile or preservation index",
        not any(
            k.endswith(
                (".cpp", ".hpp", ".mtb", ".mtbdata", ".jsonl", ".editor.json", ".py")
            )
            or "weights.bin" in k
            for k in meta["files"]
        ),
    )
    bad = t / "truncated.zip"
    bad.write_bytes(g.read_bytes()[:-45])
    reject(94, "damaged archive rejected", lambda: install(bad, t / "damage"))
    check(
        95,
        "failed installs leave no target or staging tree",
        not (t / "damage").exists()
        and not (t / "bad").exists()
        and not list(t.glob(".mtb-out-*")),
    )
    staged = t / "clean"
    install(g, staged)
    (staged / "Data/level.stage").write_bytes(b"broken")
    reject(96, "installed stage corruption detected", lambda: verify(staged), "differs")
    reject(
        97,
        "player fails on invalid stage",
        lambda: launch(staged / "MTBPlayer", t),
        "invalid saved level",
    )
    stress = Package("assets")
    for i in range(2048):
        stress.add(f"Assets/{i}.csv", str(i).encode())
    stress.publish(t / "stress.zip")
    check(
        98,
        "2048-entry compression and digest readback",
        len(verify(t / "stress.zip")["files"]) == 2048,
    )
    check(99, "clean installed launch reproduces movement", launch(exe, t) == info)
    check(
        100,
        "source and private fixture files unchanged",
        before == {x: sha(x) for x in src.rglob("*") if x.is_file()}
        and verify(installed) == meta,
    )
    need(set(cases) == set(range(1, 101)), "coverage")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="mtb-export-") as tmp:
        test(Path(sys.argv[1]).resolve(), Path(tmp))
