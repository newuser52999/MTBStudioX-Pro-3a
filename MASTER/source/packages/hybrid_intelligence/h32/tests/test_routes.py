"""Actual native H3.1 creator dispatch through all H3.2 top-level modes.
Explicit /generate remains a local command even when Online AI is selected.
No inference provider or internet connection is exercised by this test.
"""
from pathlib import Path
import hashlib,json,sys,tempfile
stage=Path(sys.argv[1]).resolve()
sys.path.insert(0,str(stage))
from mtb5 import Assistant,ROUTES
from h32_modes import MODES
weights=stage/"MASTER280/AI4/shadow/PrivateAI/VerifiedWeights"
def inventory():
    return {p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in weights.iterdir() if p.is_file()}
before=inventory(); total=0
with tempfile.TemporaryDirectory(prefix="MTB-H32-routes-") as td:
    root=Path(td); bot=Assistant(root/"profile",bridge=False)
    bot.takes=root/"takes"
    try:
        for mode in MODES:
            assert bot.ask("/ai-mode "+mode)["ok"]
            for route in ROUTES:
                r=bot.ask("/generate hybrid "+route)
                assert r["ok"] and not r["fallback"] and r["h30_math"]["rejected"]==0,(mode,route,r)
                assert Path(r["project"],"Project.mtb").is_file()
                assert len(r["h27_graph_sha256"])==64
                total+=1
                print(json.dumps(dict(mode=mode,route=route,ok=True,worker_maths="H3.1",graph=r["h27_graph_sha256"],local_generation=True)),flush=True)
    finally:bot.close()
assert inventory()==before
print(json.dumps(dict(actual_local_routes_passed=total,weight_hashes_unchanged=True,online_inference_not_run=True)))
