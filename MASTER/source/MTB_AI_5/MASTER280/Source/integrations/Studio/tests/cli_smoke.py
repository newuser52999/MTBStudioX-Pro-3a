"""Integration exercise using a local V9 document and disposable resources."""
from pathlib import Path
from tempfile import TemporaryDirectory
from hashlib import sha256
from subprocess import run
import sys
import wave

def require(success, message):
    if not success:
        raise RuntimeError(message)

def call(*args, success=True):
    result = run([sys.argv[1], *args], capture_output=True, text=True, timeout=40)
    require(result.returncode == (0 if success else 1), result.stderr + result.stdout)
    return result.stdout.strip().split()[-1] if success else None

def hashes(root):
    return {f.relative_to(root): sha256(f.read_bytes()).hexdigest()
            for f in root.rglob("*") if f.is_file()}

with TemporaryDirectory(prefix="ReCore40-") as d:
    root = Path(d)
    src, full, edit = (root/name for name in ("source", "full", "edit"))
    src.mkdir()
    with wave.open(str(src/"voice.wav"), "wb") as sound:
        sound.setparams((1, 2, 8000, 0, "NONE", ""))
        sound.writeframes(bytes(16000))
    (src/"hero.obj").write_bytes(b"v 1 0 0\n")
    (src/"shot.bin").write_bytes(b"reference test only")
    (src/"thumb.dat").write_bytes(b"thumbnail reference")
    replacement = root/"change.obj"
    replacement.write_bytes(b"v 2 0 0\n")
    doc = ('MTBHYBRID 9\n"Smoke" 1 0 0 1 0 1\n3\n'
           '1 1 0 "Hero" "hero.obj" "" 1\n'
           '2 1 4 "Line" "voice.wav" "" 1\n'
           '3 1 12 "Shot" "shot.bin" "" 1\n'
           '1 1 0 1 1\n"local" "1" "learning-source"\n'
           '0\n1\n17 1 1 2 10 0 500 ""\n0 0 1\n' + '"" 0 0 0 1\n'*64 +
           '0\n0\n"MTB_STAGE_STATE_1\n0 0 0\n"\n1\n9 0 500 2 "line" "en"\n'
           '"MTBVIDEO_SCENES 1\n1\n7 3 0 500 0 \\"scene\\" \\"thumb.dat\\"\n"\n')
    (src/"test.mtb").write_bytes(doc.encode())
    before = hashes(src)
    seal = call("recreate", src/"test.mtb", full, "copy")
    call("verify", full, seal)
    first = hashes(full)
    require(all(first.get(k)==v for k,v in before.items()),"copy mismatch")
    second = call("reedit", full/"test.mtb", edit, "edit", "1", replacement)
    call("verify", edit, second)
    call("verify", edit, seal, success=False)
    require((edit/"hero.obj").read_bytes()==replacement.read_bytes(),"replacement lost")
    for name in ("shot.bin","thumb.dat","voice.wav"):
        require((edit/name).read_bytes()==(src/name).read_bytes(),name)
    text = (edit/"test.mtb").read_text()
    for field in ('17 1 1 2 10 0 500', '9 0 500 2 "line"', '7 3 0 500 0', 'learning-source'):
        require(field in text,field)
    call("recreate", edit/"test.mtb", root/"reopened", "last")
    call("recreate", src/"test.mtb", full, "conflict", success=False)
    require(hashes(src)==before and hashes(full)==first,"original changed")
    (edit/"thumb.dat").unlink()
    call("verify", edit, second, success=False)
    call("recreate", edit/"test.mtb", root/"invalid", "invalid", success=False)
    require(not (root/"invalid").exists(),"unexpected output")
    print("PASS CLI full clone, selective edit, V9 reopen, SHA-256, audio clip, dialogue, thumbnail, scene and AI source metadata")

