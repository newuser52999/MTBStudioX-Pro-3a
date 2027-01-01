"""Reproduce against the owner's actual V280 archive without touching weights."""
import hashlib, json, sys, tempfile, shutil, subprocess, zipfile
from pathlib import Path
base=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(base/"tests"))
sys.path.insert(0,str(base/"StudyMCP"))
import test_adapter as fixtures
import h26_tools as h
archive,worker=map(Path,sys.argv[1:])
prefix="MTB_AI_5/MASTER280/"
# Copy only inert private source/test fixture text to disposable staging.
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    with zipfile.ZipFile(archive) as z:
        for n in z.namelist():
            if not n.startswith(prefix):continue
            rel=Path(n[len(prefix):])
            if rel.is_absolute() or ".." in rel.parts:raise ValueError("unsafe archive member")
            if rel.suffix==".py" or (rel.parts and rel.parts[0]=="StudyMCP" and rel.suffix in (".txt",".jsonl")):
                dst=root/rel;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(z.read(n))
    host=root/"StudyMCP/mtb_mcp.py"
    print("Original MCP SHA256",hashlib.sha256(host.read_bytes()).hexdigest())
    patch=base/"mtb_mcp_H2.6.patch"
    subprocess.run(["git","apply","--check",str(patch)],cwd=root,check=True)
    subprocess.run(["git","apply",str(patch)],cwd=root,check=True)
    shutil.copy2(base/"StudyMCP/h26_tools.py",host.parent/"h26_tools.py")
    shutil.copy2(worker,host.parent/("mtb_h26_ai_worker.exe" if sys.platform=="win32" else "mtb_h26_ai_worker"))
    meta={"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}
    checks=0
    def ck(cond, name):
        global checks
        if not cond: raise AssertionError(name)
        checks+=1
    for modern in (False,True):
        requests=[]
        def request(method,params=None,raw=None):
            p=dict(params or {})
            if modern:p["_meta"]=meta
            requests.append(raw if raw else json.dumps(dict(jsonrpc="2.0",id=len(requests)+1,method=method,params=p)))
        if modern:request("server/discover")
        else:request("initialize",{"protocolVersion":"2025-11-25"})
        request("tools/list")
        request("tools/call",{"name":"study_summary","arguments":{}})
        request("tools/call",{"name":"h26_math","arguments":fixtures.math_args("sum",[1e16,1,-1e16])})
        request("tools/call",{"name":"h26_memory","arguments":fixtures.memory()})
        request("tools/call",{"name":"h26_graph","arguments":{"graph":fixtures.graph("hybrid")}})
        request("tools/call",{"name":"h26_reedit","arguments":{"graph":fixtures.graph(),"edits":[{"id":1,"expected_revision":1,"scale_milli":1500}]}})
        request("tools/call",{"name":"h26_math","arguments":{"a":[1]}})
        request("",raw='{"jsonrpc":"2.0","id":999,"id":1000,"method":"ping"}')
        proc=subprocess.run([sys.executable,"-I","-B",str(host)],input="\n".join(requests)+"\n",text=True,capture_output=True,timeout=30)
        if proc.returncode:raise RuntimeError(proc.stderr)
        rows=[json.loads(s) for s in proc.stdout.splitlines()]
        ck(len(rows)==9,"response count")
        ck(rows[0]["result"]["serverInfo"]["version"]=="2.0.0","server version preserved")
        ck(("supportedVersions" if modern else "protocolVersion") in rows[0]["result"],"lifecycle")
        names={t["name"] for t in rows[1]["result"]["tools"]}
        ck(len(names)==15 and set(h.SCHEMAS)<=names,"15 unique tools")
        def data(i):return json.loads(rows[i]["result"]["content"][0]["text"])
        ck(data(2)["lessons"]==112,"legacy lesson preserved")
        ck(data(3)["ok"] and data(3)["hi"]+data(3)["lo"]==1,"native exact cancellation")
        ck(data(4)["ok"] and data(4)["limit_bytes"]==h.COMPACT,"budget")
        ck(data(5)["ok"] and data(5)["order"]==[1,2],"graph")
        ck(data(6)["ok"] and 2 in data(6)["invalidated"],"ReEdit")
        ck(rows[7]["error"]["code"]==-32602,"invalid args")
        ck(rows[8]["error"]["code"]==-32700,"duplicate keys rejected")
        print(("2026-07-28" if modern else "2025-11-25"),"passed",len(names),"tools")
    print(f"Existing V280 MCP: {checks}/{checks} checks passed, no model or project data modified")
