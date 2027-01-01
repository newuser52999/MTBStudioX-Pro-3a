"""Build separately from the editor. All file writes stay in a private build or test directory."""

from pathlib import Path
import argparse, os, subprocess, sys, tempfile

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
from export import Project
from package_io import need, install, sha
from fixtures import fixture


def run(*args):
    print("Running", *args, flush=True)
    subprocess.run(list(map(str, args)), check=True)


def smoke(binary, sdl):
    windows = os.name == "nt"
    suffix = ".exe" if windows else ""
    with tempfile.TemporaryDirectory(prefix="mtb-export-smoke-") as td:
        t = Path(td)
        tool = binary / ("mtb_export" + suffix)
        p = Project(tool, fixture(tool, t))
        result = p.publish(t / "Editable.zip", mode="editable")
        need(result["reopened"], "editable relocation failed")
        print("PASS sealed V9 editable package reopened", result["sha256"])
        p.publish(t / "Rig.zip", mode="assets", selection="character")
        install(t / "Rig.zip", t / "Relocated")
        need(
            sha(t / "Relocated/Data/Assets/skin-weights.csv")
            == p.pins["skin-weights.csv"],
            "skin weights differ",
        )
        print("PASS rig bundle relocated")
        if windows and not sdl:
            print(
                "Windows game launch untested. Supply --sdl with an x64 SDL2.dll for the player smoke test."
            )
            return
        target = "windows" if windows else "linux"
        result = p.publish(
            t / "Game.zip",
            mode="game",
            target=target,
            player=binary / ("mtb_player" + suffix),
            sdl=sdl,
        )
        print("PASS isolated game launch", result["launch"])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument(
        "build", type=Path, help="new build directory, or reuse with --existing"
    )
    ap.add_argument("--existing", action="store_true")
    ap.add_argument("--window", action="store_true")
    ap.add_argument("--prefix", type=Path)
    ap.add_argument("--sdl", type=Path)
    ap.add_argument("--tests", action="store_true")
    ap.add_argument("--jobs", choices=range(1, 9), type=int, default=2)
    a = ap.parse_args()
    build = a.build.resolve()
    need(not build.is_relative_to(here.parents[1]), "build outside Source")
    if not a.existing:
        build.mkdir(parents=True, exist_ok=False)
        args = [
            "cmake",
            "-S",
            here,
            "-B",
            build,
            "-DBUILD_TESTING=OFF",
            "-DCMAKE_BUILD_TYPE=Release",
            "-DPython3_EXECUTABLE=" + sys.executable,
        ]
        if os.name == "nt":
            args += ["-A", "x64"]
        if a.prefix:
            args += ["-DCMAKE_PREFIX_PATH=" + str(a.prefix.resolve())]
        run(*args)
        run("cmake", "--build", build, "--config", "Release", "--parallel", a.jobs)
    binary = build / ("Release" if os.name == "nt" else "")
    for tool in ("mtb_player", "mtb_export"):
        need(
            (binary / (tool + (".exe" if os.name == "nt" else ""))).is_file(),
            "missing " + tool,
        )
    if a.tests:
        smoke(binary, a.sdl)
        if sys.platform.startswith("linux"):
            run(
                "ctest",
                "--test-dir",
                build,
                "--output-on-failure",
                "--no-tests=error",
                "-R",
                "^ExportAcceptance$",
                "-V",
            )
    if a.window:
        from window import window

        window(binary)
    print("Export tools", binary)


if __name__ == "__main__":
    main()
