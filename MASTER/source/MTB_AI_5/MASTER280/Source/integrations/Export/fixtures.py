"""Independent V9 regression inputs. No project, profile or trainer required."""

from pathlib import Path
import hashlib, wave
from formats import run, media_tools


def fixture(tool, t):
    base = t / "base"
    base.mkdir()
    records = []

    def add(i, filename, data=None, kind=5):
        studio = (2, 1, 1, 0, 1, 3, 3, 3, 4)[i]
        mode = i % 3
        if data is not None:
            (base / filename).write_bytes(
                data if isinstance(data, bytes) else data.encode()
            )
        digest = hashlib.sha256((base / filename).read_bytes()).hexdigest()
        logical = (
            f"MTB/{studio}/{i}/{mode}/" + filename
            if i < 8
            else "MTB/Resource/" + filename
        )
        records.append(
            f'{100+len(records)} 1 {kind} "{logical}" "{filename}" "sha256:{digest}" 1\n'
        )

    tri = "v 0 0 0\nv 2 0 0\nv 0 3 0\nvt 0 0\nvt 1 0\nvt 0 1\nf 1/1 2/2 3/3\n"
    add(0, "character-surface.obj", tri, 0)
    add(
        0,
        "rest-skeleton.csv",
        "joint,name,parent,tx,ty,tz\n0,root,-1,0,0,0\n1,arm,0,1,0,0\n",
    )
    add(
        0,
        "skin-weights.csv",
        "vertex,joint0,weight0,joint1,weight1,joint2,weight2,joint3,weight3\n"
        + "".join(f"{i},0,0.75,1,0.25,0,0,1,0\n" for i in range(3)),
    )
    for i in range(3):
        add(1, f"shape-lod{i}.obj", tri.replace("2 0 0", f"{2+i} 0 0"), 7)
    add(2, "word.obj", tri.replace("3 0", "5 0"), 7)
    add(3, "navigation.obj", tri.replace("3 0", "6 0"), 7)
    add(3, "stage.ppm", b"P6\n4 4\n255\n" + bytes(range(48)), 11)
    add(4, "asset.obj", "mtllib asset.mtl\nusemtl surface\n" + tri, 7)
    add(4, "asset.mtl", "newmtl surface\nmap_Kd albedo.ppm\nnorm normal.ppm\n")
    for n, c in [("albedo", 160), ("normal", 128)]:
        add(4, n + ".ppm", b"P6\n4 4\n255\n" + bytes([c, c, 255]) * 16, 11)
    run(
        [
            media_tools(tool.parent).encode,
            "-v",
            "error",
            "-nostdin",
            "-f",
            "lavfi",
            "-i",
            "testsrc=size=64x48:rate=12:duration=1",
            "-filter_threads",
            "1",
            "-threads",
            "1",
            "-c:v",
            "rawvideo",
            "-pix_fmt",
            "bgr24",
            base / "clip.avi",
        ]
    )
    add(5, "clip.avi", kind=12)
    add(6, "cut.csv", "start,end\n0,12\n")
    with wave.open(str(base / "silence.wav"), "wb") as w:
        w.setparams((2, 2, 48000, 0, "NONE", "NONE"))
        w.writeframes(bytes(192000))
    add(7, "silence.wav", kind=4)
    for p in sorted((Path(__file__).parent / "tests").glob("*.mtbxstate")):
        add(8, p.name, p.read_bytes())
    text = (
        'MTBHYBRID 9\n"Export test" 1 0 1 1 0 1\n'
        + str(len(records))
        + "\n"
        + "".join(records)
        + "1 1 0 0 0\n0\n0\n0 0 1\n"
        + '"" 0 0 0 1\n' * 64
        + '0\n0\n"MTB_STAGE_STATE_1\n0 0 0\n"\n0\n"MTBVIDEO_SCENES 1\n0\n"\n'
    )
    file = base / "Project.mtb"
    file.write_bytes(text.encode())
    run([tool, "fixture", file, t / "sealed"])
    root = t / "sealed"
    (root / "Notices.txt").write_text("Private fixture\n")
    (root / "Project.mtb.editor.json").write_bytes(b'{"scale":1.25}')
    (root / "AI").mkdir()
    (root / "AI" / "weights.bin").write_bytes(b"PRIVATE-MARKER")
    (root / "learning.jsonl").write_bytes(b"PRIVATE-MARKER")
    (root / "source.cpp").write_bytes(b"PRIVATE-MARKER")
    return root / "Project.mtb"
