"""H2.6 typed MCP tools. No persistence, external provider, or inference.
The worker path is fixed by the installed package, never supplied by a tool call.
"""
import json
import math
import subprocess
import sys
from pathlib import Path

WORKER = Path(__file__).resolve().with_name(
    "mtb_h26_ai_worker.exe" if sys.platform == "win32" else "mtb_h26_ai_worker")
U64 = 2**64 - 1
COMPACT = 3_700_000_000
ADVANCED = 6_000_000_000
OPS = ["sum", "dot", "norm2", "expm1", "log1p", "hypot", "multiply"]
TIERS = ["fast", "guarded", "exact"]
MODES = ["native", "ai", "hybrid"]
PROFILES = ["none", "racing", "survival_horror", "platformer", "fighting", "sim_make", "fps"]
GENERATORS = ["character", "shape", "text3d", "stage", "asset", "video", "movie", "music"]
ORIGINS = ["native", "model_proposal", "hybrid_proposal", "manual"]

def integer(maximum=U64, minimum=0):
    return {"type": "integer", "minimum": minimum, "maximum": maximum}

def enum(values):
    return {"type": "string", "enum": values}

def array(items, maximum):
    return {"type": "array", "items": items, "maxItems": maximum}

def obj(props, optional=()):
    return {"type": "object", "properties": props, "required": [x for x in props if x not in optional],
            "additionalProperties": False}

BOOL = {"type": "boolean"}
NUMBER = {"type": "number"}
TIME = obj({"num": integer(10**12), "den": integer(10**6, 1)})
NODE = obj({
    "id": integer(U64, 1), "identity": integer(U64, 1), "seed": integer(),
    "revision": integer(2**32-1, 1), "generator": enum(GENERATORS), "origin": enum(ORIGINS),
    "locked": BOOL, "reserved_bytes": integer(), "scale_milli": integer(1_000_000, 1),
    "start": TIME, "duration": TIME, "receipt": {"type": "string", "pattern": "^[0-9a-f]{64}$"},
    "dependencies": array(integer(U64, 1), 64)
})
GRAPH = obj({
    "project": integer(9, 9), "schema": integer(1, 1), "mode": enum(MODES),
    "profile": enum(PROFILES), "local_players": integer(4), "human_players": integer(9),
    "seed": integer(), "budget_bytes": integer(32*1024**3, 1), "nodes": array(NODE, 512)
})
EDIT = obj({"id": integer(U64, 1), "expected_revision": integer(2**32-1, 1),
            "scale_milli": integer(1_000_000, 1), "seed": integer(),
            "start": TIME, "duration": TIME}, ("scale_milli", "seed", "start", "duration"))
SCHEMAS = {
    "h26_aml": obj({"module": integer(20,1), "values": array(NUMBER,256)}),
    "h26_math": obj({"operation": enum(OPS), "tier": enum(TIERS), "realtime": BOOL,
        "allow_offline_exact": BOOL, "relative_tolerance": {"type": "number", "exclusiveMinimum": 0, "maximum": 1},
        "a": array(NUMBER, 4096), "b": array(NUMBER, 4096)}, ("b",)),
    "h26_memory": obj({"profile": enum(["compact","advanced"]), "weights": integer(),
        "kv_cache": integer(), "workspace": integer(), "sidecar_host": integer(),
        "other_uma": integer(), "active_weight_banks": integer(255), "available_uma": integer(32*1024**3)}),
    "h26_graph": obj({"graph": GRAPH}),
    "h26_reedit": obj({"graph": GRAPH, "edits": array(EDIT, 512)}),
}
DESC = {"h26_aml": "Run one HM AML V10 binary64 module offline with up to 256 arguments.",
        "h26_math": "Evaluate an HM Maths 2.5 native numerical operation; exact tier is offline only.",
        "h26_memory": "Estimate memory admission for owner-approved 3.7 GB compact or 6 GB advanced profile; not a measurement.",
        "h26_graph": "Validate and serialize a typed V9 companion production graph, without writing projects.",
        "h26_reedit": "Stage typed node edits and report invalidation; never edit or regenerate a live project."}

def schemas():
    return [{"name": n, "description": DESC[n], "inputSchema": s,
             "annotations": {"readOnlyHint": True, "destructiveHint": False,
                             "idempotentHint": True, "openWorldHint": False}} for n,s in SCHEMAS.items()]

def validate(x, s):
    t = s["type"]
    if t == "object":
        if type(x) is not dict or not set(s["required"]) <= set(x) <= set(s["properties"]):
            raise ValueError("object fields")
        for k, v in x.items():
            validate(v, s["properties"][k])
    elif t == "array":
        if type(x) is not list or len(x)>s["maxItems"]:
            raise ValueError("array limit")
        for v in x:
            validate(v,s["items"])
    elif t == "boolean":
        if type(x) is not bool: raise ValueError("boolean")
    elif t == "integer":
        if type(x) is not int or not s["minimum"] <= x <= s["maximum"]: raise ValueError("integer")
    elif t == "number":
        if type(x) not in (int,float): raise ValueError("number")
        try:
            finite = math.isfinite(x)
        except OverflowError:
            finite = False
        if not finite or ("exclusiveMinimum" in s and x <= s["exclusiveMinimum"]) or ("maximum" in s and x>s["maximum"]):
            raise ValueError("number range")
    elif t == "string":
        if type(x) is not str or ("enum" in s and x not in s["enum"]): raise ValueError("string")
        if "pattern" in s and (len(x)!=64 or any(c not in "0123456789abcdef" for c in x)): raise ValueError("receipt")
    else:
        raise ValueError("schema")

def time(t):
    return [t["num"],t["den"]]

def graph(g):
    tokens = [g["project"],g["schema"],MODES.index(g["mode"]),PROFILES.index(g["profile"]),
              g["local_players"],g["human_players"],g["seed"],g["budget_bytes"],len(g["nodes"])]
    for n in g["nodes"]:
        tokens.extend([n["id"],n["identity"],n["seed"],n["revision"],GENERATORS.index(n["generator"]),
            ORIGINS.index(n["origin"]),int(n["locked"]),n["reserved_bytes"],n["scale_milli"],
            *time(n["start"]),*time(n["duration"]),n["receipt"],len(n["dependencies"]),*n["dependencies"]])
    return tokens

def encode(name, args):
    if name not in SCHEMAS: raise ValueError("tool")
    validate(args, SCHEMAS[name])
    if name == "h26_aml":
        if not args["values"]:raise ValueError("empty")
        return ["aml",args["module"],len(args["values"]),*args["values"]]
    if name == "h26_math":
        a,b,op = args["a"],args.get("b",[]),args["operation"]
        paired = op in ("dot","hypot","multiply")
        if (paired and len(a)!=len(b)) or (not paired and "b" in args) or (op not in ("sum","dot","norm2") and len(a)!=1):
            raise ValueError("shape")
        return ["math",OPS.index(op),TIERS.index(args["tier"]),int(args["realtime"]),
            int(args["allow_offline_exact"]),args["relative_tolerance"],len(a),*a,*b]
    if name == "h26_memory":
        return ["memory",*(args[k] for k in ("weights","kv_cache","workspace","sidecar_host","other_uma","active_weight_banks")),
                int(args["profile"]=="advanced"),args["available_uma"]]
    values = [name[4:],*graph(args["graph"])]
    if name == "h26_reedit":
        values.append(len(args["edits"]))
        for edit in args["edits"]:
            values.extend([edit["id"],edit["expected_revision"]])
            for key in ("scale_milli","seed","start","duration"):
                values.append(int(key in edit))
                if key in edit: values.extend(time(edit[key]) if key in ("start","duration") else [edit[key]])
    return values

def call(name, args):
    # One finite local worker per invocation. No shell, user-supplied paths or environment changes.
    wire = " ".join(map(str,encode(name,args)))+"\n"
    if len(wire)>1048576: raise ValueError("worker input limit")
    if not WORKER.is_file(): raise RuntimeError("H2.6 worker not installed")
    cp = subprocess.run([str(WORKER)],input=wire.encode("ascii"),stdout=subprocess.PIPE,
                        stderr=subprocess.PIPE,timeout=10,check=False)
    if cp.returncode!=0 or len(cp.stdout)>3*1024*1024:
        raise RuntimeError("H2.6 worker failed")
    result = json.loads(cp.stdout)
    if type(result) is not dict or type(result.get("ok")) is not bool:
        raise RuntimeError("H2.6 worker response")
    return result
