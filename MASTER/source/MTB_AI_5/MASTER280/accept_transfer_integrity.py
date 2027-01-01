"""Check final staging, then repeat a transfer using the installed private tools."""

from pathlib import Path
from unittest.mock import patch
import json
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from master80 import Master, command, need
from windows_host import exe
from workspace100 import Workspace, sha
from delivery100 import assemble, deploy, verify_tools


def test(build, root):
    host = exe(build / "host", "mtbstudiox_pro")
    master = Master(build, root / "Studio")
    master.attached = host
    work = Workspace(build, master)
    doc = root / "Original" / "Project.mtbx"
    command(host, "--master160", "48201", doc.parent)
    (doc.parent / "License.txt").write_bytes(b"owned licence")
    (doc.parent / "Notices.txt").write_bytes(b"credits")
    (doc.parent / "Project.mtbx.editor.json").write_bytes(b'{"zoom":1}')
    pin = work.open(doc).pins
    archive = root / "Archive.zip"
    result = work.transfer(doc, archive, "editable", "cpu")
    doc.parent.rename(root / "Offline")

    # Simulate a late writer after the real host returns a verified receipt.
    for case, message in [
        ("replace", "Transfer content mismatch"),
        ("missing", "Transfer content mismatch"),
        ("extra", "Unexpected transfer files"),
        ("count", "Transfer count mismatch"),
    ]:
        dest = root / case

        def drift(*args):
            raw = command(*args)
            stage = Path(args[-2])
            if case == "replace":
                (stage / "License.txt").write_bytes(b"altered")
            if case == "missing":
                (stage / "Notices.txt").unlink()
            if case == "extra":
                (stage / "private.jsonl").write_bytes(b"extra")
            if case == "count":
                row = json.loads(raw)
                row["files"] += 1
                return json.dumps(row)
            return raw

        with patch("workspace100.command", side_effect=drift):
            try:
                work.transfer(archive, dest, "restore", "cpu")
            except ValueError as exc:
                need(message in str(exc), str(exc))
            else:
                raise AssertionError("Published " + case)
        need(not dest.exists() and not list(root.glob(".mtb-out-*")), "Partial restore")
        need(sha(archive) == result["archive"], "Archive changed")
        print("PASS refused", case)

    good = work.transfer(archive, root / "Recovered", "restore", "cpu")
    need(work.open(good["path"]).pins == pin, "Host lost registered files")
    print("PASS exact offline recovery", len(pin))

    package = root / "Studio.zip"
    receipt = assemble(build, package)
    tools = deploy(package, root / "Tools", receipt["sha256"])
    verify_tools(tools)
    # Isolated interpreter, separate cwd, no original host or source imports.
    program = """
import sys
from pathlib import Path
base = Path(sys.argv[1])
sys.path.insert(0, str(base))
from workspace100 import Workspace, sha, verify
from master80 import Master, need
b = base / "bin"
w = Workspace(b, Master(b, Path.cwd() / "Independent"))
r = w.transfer(Path(sys.argv[2]), Path.cwd() / "From ZIP", "restore", "cpu")
p = Path(r["path"])
out = Path.cwd() / "Shape.zip"
s = w.transfer(p, out, "shape", "cpu")
need(Path(sys.modules["transfer240"].__file__).parent == base, "Wrong transfer module")
need(s["items"] == r["items"] and sha(out) == s["archive"], "Review mismatch")
files = verify(out)["files"]
for name in ("License.txt", "Notices.txt"):
    need(files[name][1] == sha(p.parent / name), "Wrong notice")
print("PASS installed selective export", s["files"])
"""
    subprocess.run([sys.executable, "-IB", "-c", program, tools, archive],
                   cwd=root, check=True, timeout=600)
    verify_tools(tools)
    need(work.open(root / "From ZIP/Project.mtbx").pins == pin, "Tool copy mismatch")
    print("PASS installed offline restore and post-run verification")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        test(Path(sys.argv[1]).resolve(), Path(folder))
