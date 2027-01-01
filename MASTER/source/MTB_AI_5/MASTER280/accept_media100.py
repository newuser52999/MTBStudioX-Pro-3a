"""Run with python -IB accept_media100.py BUILD [--media-archive PINNED_ZIP]."""

from pathlib import Path
import argparse, copy, os, shutil, sys, tempfile
from fractions import Fraction

BASE = Path(__file__).resolve().parent
sys.path.insert(0, str(BASE))
from workspace100 import Workspace
from master80 import Master
from media100 import MEDIA, add_media, check_media, stage_media
from package_io import Package, install, need, sha
from formats import run, probe, media_tools, bundled_tools, aac_samples


def refuse(fn, reason):
    try:
        fn()
    except ValueError as exc:
        need(reason in str(exc), str(exc))
    else:
        raise AssertionError("Unexpected success " + reason)


def timeline(w, root):
    folder = root / "Movie 电影"
    folder.mkdir()
    original = BASE / "Source/WindowsNext/Tests/fixtures/timeline_sound.mp4"
    clip = folder / "clip.mp4"
    doc = folder / "Show.mtb"
    tools = media_tools(w.tool.parent)

    def register():
        doc.write_bytes(
            (
                'MTBHYBRID 9\n"Movie test" 1 0 1 1 0 1\n1\n'
                + f'100 1 12 "MTB/3/5/2/clip.mp4" "clip.mp4" "sha256:{sha(clip)}" 1\n'
                + "1 1 0 0 0\n0\n0\n0 0 1\n"
                + '"" 0 0 0 1\n' * 64
                + '0\n0\n"MTB_STAGE_STATE_1\n0 0 0\n"\n0\n"MTBVIDEO_SCENES 1\n0\n"\n'
            ).encode()
        )

    shutil.copyfile(original, clip)
    register()
    for key in ("License.txt", "Notices.txt", "Show.mtb.editor.json"):
        p = w.open(doc)
        path = folder / key
        path.write_bytes(b'{"scale":1}')
        refuse(lambda: p.build("editable"), "new companion")
        p = w.open(doc)
        path.write_bytes(b'{"scale":2}')
        refuse(lambda: p.build("editable"), "changed source")
    print("PASS three new and three replaced companions refused")
    project = w.open(doc)
    bundle = root / "editable.zip"
    manifest = w.export(doc, bundle, "editable")
    folder.rename(root / "offline")
    w.install(bundle, root / "Installed", manifest["sha256"])
    doc = root / "Installed/Project/Show.mtb"
    clip = doc.parent / "clip.mp4"
    folder = doc.parent
    need(w.open(doc).pins == project.pins, "offline copy differs")
    print("PASS V9 editable installation with source offline")
    for count in (1, 3, 8):
        out = root / f"preview-{count}.mp4"
        w.open(doc).media(clip.name, out, "sdr", frames=count)
        v, a = probe(out, tools)
        need(int(v["nb_frames"]) == count, "preview frames")
        need(Fraction(a["duration"]) == Fraction(count, 10), "preview AAC")
        print("PASS preview", count, v["duration"], a["duration"])
    for sample_rate, duration in [(48000, "1"), (48000, "1.25"), (44100, "0.8")]:
        if duration != "1":
            clip.unlink()
            run(
                [
                    tools.encode,
                    "-v",
                    "error",
                    "-i",
                    original,
                    "-f",
                    "lavfi",
                    "-i",
                    f"anullsrc=r={sample_rate}:cl=mono:d={duration}",
                    "-map",
                    "0:v:0",
                    "-map",
                    "1:a:0",
                    "-c:v",
                    "copy",
                    "-c:a",
                    "aac",
                    "-movie_timescale",
                    str(sample_rate),
                    clip,
                ]
            )
            register()
        out = root / f"movie-{duration}.mp4"
        v0, a0 = probe(clip, tools)
        need(Fraction(a0["duration"]) == Fraction(duration), "source duration")
        w.export(doc, out, "media", "sdr", clip.name)
        v, a = probe(out, tools)
        need(v["nb_frames"] == v0["nb_frames"], "lost video frames")
        need(
            Fraction(a["time_base"]) * int(a["duration_ts"]) == Fraction(duration),
            "changed AAC timeline",
        )
        print("PASS full movie", sample_rate, v["duration"], a["duration"])
        flac = out.with_suffix(".flac")
        w.export(doc, flac, "media", "flac", clip.name)
        (track,) = probe(flac, tools)
        need(int(track["duration_ts"]) == int(a0["duration_ts"]), "PCM count")
        print("PASS lossless extraction", track["duration_ts"])
    for bad in ({"duration_ts": 0}, {"time_base": "1/1000"}, {"time_base": "1/0"}):
        need(aac_samples(clip, dict(a0, **bad)) is None, "inexact sample limit")


def package(archive, root):
    # Exercise the media portion alone, without manufacturing Windows workers.
    pkg = Package("studio-tools", "windows")
    path = root / "portable.zip"
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        add_media(pkg, root, tmp, archive)
        result = pkg.publish(path)
    index = install(path, root / "Tools", result["sha256"])
    check_media(index)
    need(len(index["files"]) == len(MEDIA) == 18, "inventory")
    folder = root / "Tools/bin/export/media"
    bundled_tools(folder)
    print("PASS 18 pinned files, ZIP readback and installation", result["sha256"])
    for name in ("media/ffprobe.exe", "media/LICENSE", "media/licenses/zlib.txt"):
        bad = copy.deepcopy(index)
        del bad["files"]["bin/export/" + name]
        refuse(lambda: check_media(bad), "Wrong Windows media")
    bad = copy.deepcopy(index)
    bad["files"]["extra/FFmpeg.exe"] = [0, "0" * 64]
    refuse(lambda: check_media(bad), "Wrong Windows media")
    extra = folder / "unexpected.dll"
    extra.write_bytes(b"inert test data")
    refuse(lambda: bundled_tools(folder), "Windows media inventory")
    extra.unlink()
    licence = folder / "LICENSE"
    content = licence.read_bytes()
    licence.unlink()
    refuse(lambda: bundled_tools(folder), "Windows media inventory")
    licence.write_bytes(content + b"changed")
    refuse(lambda: bundled_tools(folder), "Windows media inventory")
    licence.write_bytes(content)
    bundled_tools(folder)
    print("PASS installed media drift rejected and original restored")
    (folder / "ffprobe.exe").write_bytes(b"wrong")
    refuse(lambda: bundled_tools(folder), "unexpected media binary")
    refuse(
        lambda: add_media(Package("studio-tools", "windows"), root, root, path),
        "archive hash mismatch",
    )
    print("PASS six media mismatch cases refused")

    # A rejected archive leaves no media in the new build. A successful
    # extraction cannot be replaced by a second attempt in the same folder.
    build = root / "fresh Windows build"
    build.mkdir()
    refuse(lambda: stage_media(build, path), "archive hash mismatch")
    need(not list(build.iterdir()), "partial installation from rejected input")
    staged = stage_media(build, archive)
    refuse(lambda: stage_media(build, archive), "destination already exists")
    need(
        {f.relative_to(build).as_posix(): sha(f) for f in staged.rglob("*") if f.is_file()}
        == MEDIA,
        "staged inventory drift",
    )
    bundled_tools(staged)
    print("PASS private staging, rejected archive and exclusive retry")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("build", type=Path)
    ap.add_argument(
        "--media-archive", type=Path, default=os.environ.get("MTB_FFMPEG_ARCHIVE")
    )
    args = ap.parse_args()
    with tempfile.TemporaryDirectory() as d:
        t = Path(d)
        build = args.build.resolve()
        timeline(Workspace(build, Master(build, t / "Studio")), t)
        if args.media_archive:
            package(args.media_archive, t)
