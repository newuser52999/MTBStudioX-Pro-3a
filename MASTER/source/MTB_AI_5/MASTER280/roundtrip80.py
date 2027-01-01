"""Additional Windows-format project checks on the portable host."""

from pathlib import Path
import sys, tempfile, zipfile

base = Path(__file__).resolve().parent
sys.path.insert(0, str(base))
from master80 import Master, command, need, contents, digest
from preview80 import compare

build = Path(sys.argv[1]).resolve()
config = sys.argv[2] if len(sys.argv) > 2 else "Release"
with tempfile.TemporaryDirectory(prefix="Windows80-") as tmp:
    root = Path(tmp)

    def session(name):
        return Master(build, root / name, config)

    m = session("workspace")
    raw = root / "Shape Source"
    command(m.s.gen, raw, "native", "shape", "--windows")
    original = raw / "Project.mtbx"
    command(m.p, "verify", original)
    first = m.recreate(original)
    print("PASS Windows .mtbx -> sealed project", flush=True)
    args = dict(take=m.takes()[0], mode="native", seed=1234)
    samples = []
    review = m.edit(args, inspect_candidate=lambda a, b: samples.append(compare(a, b)))
    need(samples[0] and samples[0][1] != samples[0][2], "preview not distinct")
    next_dir = m.edit(args, review["approval"])
    need(first != next_dir and m.verify() == next_dir, "revision")
    print("PASS Indexed input to selective revision and geometry preview", flush=True)
    m.export(root / "shape.zip")
    with zipfile.ZipFile(root / "shape.zip") as z:
        z.extractall(root / "unpacked")
    restored = session("another").recreate(root / "unpacked/Project.mtb")
    need(contents(restored) == contents(next_dir), "archive reconstruction")
    print("PASS ReCreate indexed revision after archive export", flush=True)
    human = base / "Source/integrations/Master/Human2001"
    s = session("person")
    result = s.recreate(human / "Human2001.mtbx")
    need(
        len(contents(result)) == 4
        and all(digest(human / n) == h for n, h in contents(result).items()),
        "Human V2001",
    )
    print("PASS Human V2001 and three companion files byte-identical", flush=True)
