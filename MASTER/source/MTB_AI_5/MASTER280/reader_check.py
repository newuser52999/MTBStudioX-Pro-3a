"""Build a separate V9 reader from a pre-existing WindowsNext checkout."""

from pathlib import Path
import subprocess, tempfile, sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from windows_host import exe, sha


def reader_probe(source, build, kit, jobs):
    reader_build = build / "separate-reader"
    subprocess.run(
        [
            "cmake",
            "-S",
            kit / "compat",
            "-B",
            reader_build,
            "-DCMAKE_BUILD_TYPE=Release",
            "-DMTB_NATIVE_SOURCE=" + source.as_posix(),
        ],
        check=True,
    )
    subprocess.run(
        [
            "cmake",
            "--build",
            reader_build,
            "--config",
            "Release",
            "--parallel",
            str(jobs),
        ],
        check=True,
    )
    return exe(reader_build, "check_reader")


def test(reader, worker, project, kit):
    human = kit / "Source/integrations/Master/Human2001/Human2001.mtbx"
    with tempfile.TemporaryDirectory(prefix="Reader80-") as folder:
        root = Path(folder)
        out = root / "Generated Project"
        saved = root / "Save As"
        saved.mkdir()
        subprocess.run(
            [worker, out, "hybrid", "all", "--source", human, "--windows"],
            check=True,
            timeout=600,
        )
        doc = out / "Project.mtbx"
        again = saved / doc.name
        subprocess.run([project, "save-as", doc, again], check=True)
        for path in [human, doc, again]:
            start = sha(path)
            subprocess.run([reader, path], check=True, timeout=180)
            if sha(path) != start:
                raise ValueError("Source changed")
        out.rename(root / "Offline")
        subprocess.run([reader, again], check=True, timeout=180)
        with open(saved / "Assets/Human2001.glb", "r+b") as f:
            f.seek(128)
            byte = f.read(1)[0]
            f.seek(128)
            f.write(bytes([byte ^ 1]))
        p = subprocess.run([reader, again], timeout=180)
        if p.returncode != 3:
            raise ValueError("Reader did not reject damaged GLB")
        print(
            "PASS external reader, Human 2001, all engines, Save As, source offline and corrupt model rejection"
        )


if __name__ == "__main__":
    source = Path(sys.argv[1]).resolve(strict=True)
    build = Path(sys.argv[2]).resolve(strict=True)
    kit = Path(__file__).resolve().parent
    test(
        reader_probe(source, build, kit, 2),
        exe(build, "mtb_generate"),
        exe(build / "storage", "mtb_project"),
        kit,
    )
