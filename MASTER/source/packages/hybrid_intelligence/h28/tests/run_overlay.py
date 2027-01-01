"""Re-use the existing H2.7 tests with a tiny H2.8 delta in a temporary directory."""
import subprocess,sys,tempfile,shutil
from pathlib import Path
here=Path(__file__).resolve().parent
stage=Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix="MTB-H28-overlay-") as td:
    target=Path(td)/"test_overlay.py"
    shutil.copyfile(here.parents[1]/"h27/tests/test_overlay.py",target)
    patch=here/"H2.8_overlay_test.patch"
    subprocess.run(["git","apply","--check",str(patch)],cwd=td,check=True)
    subprocess.run(["git","apply",str(patch)],cwd=td,check=True)
    subprocess.run([sys.executable,"-B",str(target),str(stage)],check=True)
