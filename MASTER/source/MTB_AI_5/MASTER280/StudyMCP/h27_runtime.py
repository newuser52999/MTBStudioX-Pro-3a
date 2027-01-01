"""H2.7 native-first coordination over the existing H2.6 worker and V280 search.
No weights are modified; no retrieval text can execute commands.
"""
import hashlib
import json
import subprocess
import sys
from pathlib import Path
import h26_tools as h26
from search import Search

COMPACT=h26.COMPACT
ADVANCED=h26.ADVANCED
ROUTES=tuple(h26.GENERATORS)
MODES=tuple(h26.MODES)
CAPS={"compact":COMPACT,"advanced":ADVANCED}
PROBE=Path(__file__).resolve().with_name("mtb_h27_device_probe.exe" if sys.platform=="win32" else "mtb_h27_device_probe")
# Installed owner-approved addendum. Source records stay immutable; no auto-import from arbitrary folders.
LEDGER=Path(__file__).resolve().with_name("maths_H2_learning.mtbledger")

def cap(profile):
    if type(profile) is not str or profile not in CAPS:raise ValueError("Choose compact or advanced")
    return CAPS[profile]

def memory_plan(profile,weights,host,free,kind):
    """Conservative preflight estimate; actual live process uses the original RSS guard.
    OS reserve is additional to the AI cap; no GPU/NPU allocation is inferred.
    """
    limit=cap(profile)
    if kind not in ("text","vision") or any(type(i) is not int or i<0 for i in (weights,host,free)):
        raise ValueError("Invalid admission inputs")
    if weights==0:raise ValueError("Missing weight inventory")
    available=max(0,min(limit,free-2_000_000_000))
    contexts=((2048,72,192_000_000),) if kind=="vision" else ((16384,2560,512_000_000),(12288,2048,416_000_000),(8192,1536,320_000_000),(4096,1024,160_000_000))
    for context,reply,kv in contexts:
        result=h26.call("h26_memory",dict(profile=profile,weights=weights,kv_cache=kv,
                    workspace=450_000_000,sidecar_host=host,other_uma=120_000_000,
                    active_weight_banks=1,available_uma=available))
        if result["ok"]:return dict(context=context,reply=reply,estimate=result["total_bytes"],limit=result["limit_bytes"])
    raise MemoryError("No admitted local model context; native remains available")

def select_model(task):
    if task=="image_caption":return "vision"
    if task in ("chat","maths","code","review","plan","design"):return "text"
    if task in ("native","generate"):return None
    raise ValueError("Unknown model task")

def model_plan(mode,source):
    if mode not in MODES or source not in ("text","image"):raise ValueError("Unsupported mode or input")
    # Text generator itself uses existing V280 specialist weights, not a new full LLM.
    if mode=="native":return []
    return [select_model("image_caption"),select_model("design")] if source=="image" else []

def engine_graph(route,mode,seed=42,profile="compact",size=None,brief=""):
    if route not in ROUTES or mode not in MODES or type(seed) is not int or not 0<=seed<=0xffffffff:
        raise ValueError("Invalid generator route/mode/seed")
    if size is not None and (route!="character" or type(size) not in (int,float) or not 0<=size<=1):
        raise ValueError("Invalid size")
    if type(brief) is not str or len(brief)>256:raise ValueError("Invalid brief")
    source=hashlib.sha256(json.dumps([route,mode,seed,size,brief],ensure_ascii=True,separators=(",",":")).encode()).hexdigest()
    # V9 companion descriptor for one explicit generator invocation.
    # Zero reserved_bytes means unmeasured here; never interpreted as a memory fit.
    node=dict(id=1,identity=1,seed=seed,revision=1,generator=route,
              origin={"native":"native","ai":"model_proposal","hybrid":"hybrid_proposal"}[mode],
              locked=False,reserved_bytes=0,scale_milli=1000,
              start=dict(num=0,den=1),duration=dict(num=0,den=1),dependencies=[],receipt=source)
    graph=dict(project=9,schema=1,mode=mode,profile="none",local_players=0,human_players=0,
               seed=seed,budget_bytes=cap(profile),nodes=[node])
    result=h26.call("h26_graph",{"graph":graph})
    if not result["ok"] or result["order"]!=[1]:raise ValueError("H2.6 graph rejected")
    raw=bytes.fromhex(result["canonical_ir_hex"])
    # size remains an actual generator argument; it is not represented by scale_milli.
    return dict(graph_sha256=hashlib.sha256(raw).hexdigest(),graph=result["canonical_ir_hex"],
                route=route,mode=mode,seed=seed,size=size,profile=profile,memory_measured=False)

PROBE_COUNTERS=("system_usable_bytes","system_available_bytes","dxgi_local_budget","dxgi_local_usage",
                "dxgi_nonlocal_budget","dxgi_nonlocal_usage")
def probe():
    if not PROBE.is_file():return dict(cpu=True,amd_d3d12=None,npu_dxcore=None,probe="not installed",inference="cpu_only",
                                      **dict.fromkeys(PROBE_COUNTERS))
    p=subprocess.run([str(PROBE)],capture_output=True,timeout=5,check=False)
    if p.returncode or len(p.stdout)>4096:raise RuntimeError("Device probe failed")
    data=json.loads(p.stdout)
    if set(data)!={"cpu","amd_d3d12","npu_dxcore","probe","inference",*PROBE_COUNTERS} or data["cpu"] is not True or data["inference"]!="cpu_only":
        raise RuntimeError("Unexpected device probe")
    for key in ("amd_d3d12","npu_dxcore"):
        if data[key] is not None and type(data[key]) is not bool:raise RuntimeError("Bad probe")
    for key in PROBE_COUNTERS:
        if data[key] is not None and (type(data[key]) is not int or not 0<=data[key]<=h26.U64):raise RuntimeError("Invalid hardware counter")
    return data

def preview_backend(requested,devices):
    # Existing V280 preview worker does its own device verification, and fails
    # explicit Radeon requests rather than reporting CPU as Radeon.
    if requested not in ("cpu","auto","radeon"):raise ValueError("Unknown preview backend")
    if requested=="radeon" and devices.get("amd_d3d12") is not True:
        raise RuntimeError("Radeon preview unavailable; CPU remains available")
    return "radeon" if devices.get("amd_d3d12") is True and requested in ("auto","radeon") else "cpu"

def _fnv(data):
    h=14695981039346656037
    for b in data:h=((h^b)*1099511628211)&((1<<64)-1)
    return f"{h:016x}".encode()

def ledger_rows(path=LEDGER):
    if not path.is_file():return []
    if path.is_symlink() or path.stat().st_size>4*1024*1024:raise ValueError("Invalid maths ledger")
    rows=[]
    ids=set()
    for line in path.read_bytes().splitlines():
        body,sep,check=line.rpartition(b"#")
        if not sep or _fnv(body)!=check or not body.startswith(b"MTBHI_LEDGER_V1|"):
            raise ValueError("Maths ledger checksum or schema")
        rest=body[len(b"MTBHI_LEDGER_V1|"):];fields=[]
        while rest:
            n,sep,tail=rest.partition(b":")
            if not sep or not n.isdigit() or len(n)>7:raise ValueError("Maths ledger length")
            count=int(n)
            if tail[count:count+1]!=b"|":raise ValueError("Maths ledger framing")
            fields.append(tail[:count].decode("utf8"));rest=tail[count+1:]
        if len(fields)!=15 or not fields[0] or fields[0] in ids:raise ValueError("Maths ledger identity")
        ids.add(fields[0])
        rows.append(dict(id=fields[0],module=fields[1]+" "+fields[2],lesson=fields[9]+" "+fields[10],
                        proposed_check=fields[11]+" Evidence: "+fields[5],origin="maths-ledger"))
    return rows

def sparse_hits(index,query,profile):
    if type(query) is not str or not query.strip() or len(query)>256:raise ValueError("Invalid sparse query")
    limit=3 if cap(profile)==COMPACT else 6
    return index.find(query)[:limit]

def compact_refs(hits,profile):
    """Deduplicate only ephemeral context by content. Never delete source records.
    Existing source priority remains stable, bounded UTF-8 data with source IDs.
    """
    limit=3 if cap(profile)==COMPACT else 6
    byte_limit=2048 if profile=="compact" else 4096
    out={};seen=set();used=0
    for key,value in hits.items():
        if key=="Local image (unverified)":return hits # image evidence has its own existing required budget
        if type(key) is not str or type(value) is not str:raise ValueError("Invalid retrieved entry")
        normalized=" ".join(value.split())
        if not normalized or normalized in seen:continue
        cost=len(json.dumps({key:value},ensure_ascii=False).encode())
        if len(out)>=limit:break
        if used+cost>byte_limit:continue
        seen.add(normalized);out[key]=value;used+=cost
    return out
