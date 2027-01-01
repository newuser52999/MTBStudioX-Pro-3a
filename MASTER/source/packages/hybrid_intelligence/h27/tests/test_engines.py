"""Run actual patched V280 generator adapter using the freshly built native executable.
All outputs are disposable. User's original weights are only read.
"""
import concurrent.futures, hashlib, json, os, sys, tempfile, time
from pathlib import Path
root=Path(sys.argv[1]).resolve()
sys.path.insert(0,str(root))
import engine5
worker=root/"host"/("Release/mtb_generate.exe" if os.name=="nt" else "mtb_generate")
weights=root/"MASTER280/AI4/shadow/PrivateAI/VerifiedWeights"
def inventory():
    return {p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(weights.iterdir()) if p.is_file()}
before=inventory()
def run(job):
    route,mode,profile=job
    start=time.monotonic()
    with tempfile.TemporaryDirectory(prefix="MTB-H27-engine-") as temp:
        try:
            r=engine5.generate(worker,weights,Path(temp),route,mode,seed=42,profile=profile)
            assert r["ok"] and len(r["h27_graph_sha256"])==64 and Path(r["project"],"Project.mtb").is_file()
            return dict(route=route,mode=mode,profile=profile,ok=True,fallback=r["fallback"],graph=r["h27_graph_sha256"],
                        seconds=round(time.monotonic()-start,3),receipt=r["text"].split(" — reopened ")[0])
        except Exception as e:
            return dict(route=route,mode=mode,profile=profile,ok=False,error=str(e)[:300],seconds=round(time.monotonic()-start,3))
jobs=[(route,mode,profile) for route in engine5.ROUTES for mode in engine5.MODES for profile in ("compact","advanced")]
results=[]
with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
    for future in concurrent.futures.as_completed([pool.submit(run,j) for j in jobs]):
        result=future.result();results.append(result);print(json.dumps(result),flush=True)
assert inventory()==before,"weights changed!"
print(json.dumps(dict(total=len(results),passed=sum(r["ok"] for r in results),fallback=sum(r.get("fallback",False) for r in results),
 weights_sha256_before_after_equal=True,scope="actual archived V280 native generator plus H2.6 graph preflight; not live Windows or LLM inference")),flush=True)
sys.exit(0 if all(r["ok"] for r in results) else 1)
