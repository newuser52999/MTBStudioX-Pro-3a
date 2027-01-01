"""Existing native V280 preview worker parity/fallback check, synthetic pixels only."""
import json,hashlib,subprocess,sys
from pathlib import Path
root=Path(sys.argv[1]).resolve()
worker=root/"host"/("Release/mtb_preview200.exe" if sys.platform=="win32" else "mtb_preview200")
raw=bytes([64,128,192,255])*(256*144)
p=subprocess.run([str(worker),"cpu","1"],input=raw,capture_output=True,timeout=30,check=True)
info,sep,pixels=p.stdout.partition(b"\n")
r=json.loads(info)
assert sep and r["backend"]=="cpu" and pixels==bytes([64,128,192,255])*(512*288)
print(json.dumps(dict(cpu_preview=True,sha256=hashlib.sha256(pixels).hexdigest(),width=512,height=288)))
if sys.platform!="win32":
    q=subprocess.run([str(worker),"radeon","1"],input=raw,capture_output=True,timeout=30)
    assert q.returncode==11 and not q.stdout
    print("Explicit Radeon rejected on Linux; no CPU result mislabeled GPU.")
