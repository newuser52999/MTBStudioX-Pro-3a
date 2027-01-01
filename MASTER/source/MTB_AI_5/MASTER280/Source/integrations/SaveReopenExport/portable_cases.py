"""Run the project CLI and reopen its results with the source offline."""
from pathlib import Path
import hashlib
import shutil
import subprocess
import sys
import tempfile

project, reopen, fixture = map(lambda f: Path(f).resolve(), sys.argv[1:])


def run(*args, code=0):
    result = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode != code:
        raise RuntimeError((args, result.returncode, result.stdout[-600:]))
    return result.stdout


def files(root):
    return {
        f.relative_to(root).as_posix(): hashlib.sha256(f.read_bytes()).hexdigest()
        for f in root.rglob("*") if f.is_file()
    }


def require(ok, reason):
    if not ok:
        raise RuntimeError(reason)


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    home = root / "original"
    shutil.copytree(fixture, home)
    src = home / "Human2001.mtbx"
    (home / "License.txt").write_bytes(b"project license")
    (home / "private.jsonl").write_bytes(b"local only")
    before = files(home)
    run(project, "verify", src)
    expected = b"editor_bytes=%d " % (home / (src.name + ".editor.json")).stat().st_size
    require(expected in run(reopen, "open", src), "missing original settings")
    copy = root / "Save" / "Résumé-東京.mtbx"
    export = root / "Export" / "Project.mtb"
    for rel in [copy.name + ".editor.json", "Notices.txt", "License.txt", "Assets/Portrait.png"]:
        target = copy.parent / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(b"keep existing")
        snapshot = files(copy.parent)
        run(project, "save-as", src, copy, code=4)
        require(files(copy.parent) == snapshot, "destination changed on conflict " + rel)
        target.unlink()
    shutil.copyfile(home / "Notices.txt", copy.parent / "Notices.txt")
    run(project, "save-as", src, copy)
    run(project, "export", src, export.parent)
    require(files(home) == before, "source changed")
    home.rename(root / "offline")
    for doc in (copy, export):
        run(project, "verify", doc)
        require(expected in run(reopen, "open", doc), "settings lost on reopen")
        actual = files(doc.parent)
        require("private.jsonl" not in actual, "unrelated profile data copied")
        for name, digest in before.items():
            if name in (src.name, "private.jsonl"):
                continue
            rel = name.replace(src.name, doc.name)
            require(actual.get(rel) == digest, "lost or altered " + rel)
    print("Save As and export reopened offline with matching settings, notices, license, GLB and PNG")
