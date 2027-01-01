"""Test a preserved V9 scene and a second take through the private application."""

from pathlib import Path
import sys, tempfile, subprocess

sys.path.insert(0, str(Path(__file__).resolve().parent))
from panel import checked_tools, submit
from windows_host import sha


def trial(report, fixture=False):
    tools = checked_tools(report, fixture)

    def run(key, *args):
        return subprocess.run(
            [tools[key], *args], check=True, capture_output=True, timeout=180
        ).stdout

    def snapshot(folder):
        return {p.relative_to(folder): sha(p) for p in folder.rglob("*") if p.is_file()}

    with tempfile.TemporaryDirectory(prefix="Edit80-") as folder:
        base = Path(folder)
        doc = submit(tools, base / "original", "native", "stage")
        run(
            "preserve",
            "set",
            doc,
            base / "scene",
            "10",
            "11",
            "0",
            "0",
            "500",
            "Workshop",
            "25",
        )
        source = base / "scene/Project.mtb"
        original = snapshot(source.parent)
        listing = run("preserve", "list", source)
        if b"Workshop" not in listing:
            raise ValueError("Scene missing")
        new = base / "second"
        run(
            "app",
            "--master80",
            new,
            "native",
            "stage",
            "--source",
            source,
            "--take",
            "2",
        )
        extended = new / "Project.mtbx"
        run("preserve", "verify", extended)
        if len(list((new / "Generated").iterdir())) != 2:
            raise ValueError("Missing take")
        copied = submit(tools, base / "Copy", "native", "stage", extended, save=True)
        if snapshot(source.parent) != original:
            raise ValueError("Source changed")
        for doc in (extended, copied):
            if listing != run("preserve", "list", doc):
                raise ValueError("Edit record drift")
        print(
            "PASS scene values, seed, name and tick preserved through second take and Save As"
        )


if __name__ == "__main__":
    trial(sys.argv[1])
