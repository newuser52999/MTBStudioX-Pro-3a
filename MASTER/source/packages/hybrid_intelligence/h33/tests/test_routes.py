"""24 actual local H3.1 builds from H3.3 validated plans.
Online provider text uses fixtures; no real inference/external data."""
import hashlib,json,os,sys,tempfile
from pathlib import Path
from unittest.mock import patch
stage=Path(sys.argv[1]).resolve()
sys.path.insert(0,str(stage))
from mtb5 import Assistant,ROUTES
from h33_online import SPECS
weights=stage/"MASTER280/AI4/shadow/PrivateAI/VerifiedWeights"
def inventory():
    return {p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in weights.iterdir() if p.is_file()}
before=inventory();total=0
with tempfile.TemporaryDirectory(prefix="MTB-H33-routes-") as td:
    root=Path(td);bot=Assistant(root/"profile",bridge=False)
    bot.takes=root/"takes"
    try:
        for mode in ("local","online","mixed"):
            bot.ask("/ai-mode "+mode)
            for route in ROUTES:
                request=dict(task="engine",route=route,prompt="original sample")
                proposal=dict(route=route,seed=21,brief={"character":"","shape":"","text3d":"low neutral calm rock","stage":"low neutral calm rooms","asset":"low neutral calm rock stone","video":"low neutral calm loop","movie":"low neutral calm sequence","music":"low neutral calm instrumental"}[route])
                if mode=="local":
                    request["providers"]=["native"]
                else:
                    request.update(providers=["claude"] if mode=="online" else ["native","claude"],send_prompt=True)
                with patch.dict(os.environ,{"ANTHROPIC_API_KEY":"test-fixture","MTB_CLAUDE_MODEL":"fixture-model"}),patch("h33_online.request",return_value=json.dumps(proposal)):
                    result=json.loads(bot.ask("/best "+json.dumps(request))["text"])
                assert result["selected_provider"],result
                assert result["proposal"]["route"]==route
                assert result["selected_provider"]==("native" if mode=="local" else "claude")
                r=bot.ask("/build-engine "+json.dumps(dict(mode="hybrid",proposal=result["proposal"])))
                assert r["ok"] and not r["fallback"] and r["h30_math"]["rejected"]==0,(mode,route,r)
                assert Path(r["project"],"Project.mtb").is_file()
                assert len(r["h27_graph_sha256"])==64
                # Exact same typed plan receipt was used for execution.
                picked=next(x for x in result["results"] if x["provider"]==result["selected_provider"])
                assert picked["graph_sha256"]==r["h27_graph_sha256"]
                total+=1
                print(json.dumps(dict(mode=mode,route=route,ok=True,worker_maths="H3.1",graph=r["h27_graph_sha256"],model_fixture=mode!="local",maths=r["h30_math"])),flush=True)
    finally:bot.close()
assert inventory()==before
print(json.dumps(dict(actual_local_routes_passed=total,weight_hashes_unchanged=True,online_inference_not_run=True)))
