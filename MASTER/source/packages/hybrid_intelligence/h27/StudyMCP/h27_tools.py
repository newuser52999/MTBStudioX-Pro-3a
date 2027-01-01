"""Read-only additions to existing StudyMCP. No second MCP server."""
import h26_tools as h26
import h27_runtime as r
from functools import lru_cache
import MTB_Study
import diagnostics

SCHEMAS={
 "h27_route":h26.obj({"engine":h26.enum(list(r.ROUTES)),"mode":h26.enum(list(r.MODES)),
    "source":h26.enum(["text","image"]),"profile":h26.enum(list(r.CAPS)),"seed":h26.integer(0xffffffff)}),
 "h27_retrieve":h26.obj({"query":{"type":"string","minLength":1,"maxLength":256},"profile":h26.enum(list(r.CAPS))}),
 "h27_device":h26.obj({}),
}
DESCS={"h27_route":"Validate a V9 generator route and report required sequential model stages; no generator or model load.",
       "h27_retrieve":"Retrieve sparse study and verified-format maths ledger references from existing BM25; no file modification.",
       "h27_device":"Read-only device detection. Detection does not verify inference acceleration."}

def schemas():
    return [{"name":n,"description":DESCS[n],"inputSchema":s,"annotations":
             {"readOnlyHint":True,"destructiveHint":False,"idempotentHint":True,"openWorldHint":False}} for n,s in SCHEMAS.items()]

@lru_cache(maxsize=1)
def index():
    cards=MTB_Study.load()
    idx=r.Search(diagnostics.research())
    idx.add([dict(id="study-"+k,module=v[0],lesson=v[2][6:],proposed_check=v[4][7:]) for k,v in cards.items()])
    idx.add(r.ledger_rows())
    return idx

def call(name,args):
    if name not in SCHEMAS:raise ValueError("Unknown H2.7 tool")
    h26.validate(args,SCHEMAS[name])
    if name=="h27_device":return r.probe()
    if name=="h27_retrieve":
        rows=r.sparse_hits(index(),args["query"],args["profile"])
        return dict(ok=True,results=[dict(id=x["id"],title=x["module"],text=x["lesson"][:360],
              source=x.get("origin","research_proposal" if "module_id" in x else "study")) for x in rows])
    out=r.engine_graph(args["engine"],args["mode"],args["seed"],args["profile"])
    out.update(ok=True,model_stages=r.model_plan(args["mode"],args["source"]),
               inference_backend="cpu",preview_backend=r.preview_backend("auto",r.probe()),
               live_generation=False,model_loaded=False)
    return out

# Stable top-level response contracts, preserving the original text fallback.
# Complex native receipt arrays retain their existing versioned nested structure.
I="integer"; S="string"; B="boolean"; A="array"; O="object"; N="number"
FIELDS={
 "study_summary":({"lessons":I,"progress":S},{}),
 "search_lessons":({"matches":A},{}),
 "get_lesson":({"number":I,"title":S,"principle":S,"question":S},{}),
 "motion_cue":({"tick":I,"cut":I,"sample48k":I,"sample44k":I,"hz":I},{}),
 "preview_engine":({"seed":I,"format":I,"host":S,"generator":S,"items":A,"device":O,"size":[N,"null"],"changedFiles":[A,"null"],"changedPixels":[I,"null"]},{}),
 "engine_lessons":({"numbers":A},{}),
 "research_module":({"proposals":A,"verified":B},{}),
 "mtb_research_search":({"scope":S,"count":I,"matches":A},{}),
 "master_status":({"engines":A,"modes":A,"format":S,"attached":B,"liveProfile":S,"hardware":S},{}),
 "local_prop_preview":({"engine":S,"still_png_base64":S,"ticks":I,"hz":I},{}),
 "evaluate_engines":({"scope":S,"rows":A},{}),
 "h26_math":({"ok":B,"status":I,"tier":I,"hi":[N,"null"],"lo":[N,"null"],"relative_estimate":[N,"null"],"escalated":B},{}),
 "h26_memory":({"ok":B,"status":I,"total_bytes":I,"limit_bytes":I},{}),
 "h26_graph":({"ok":B,"error":I,"node":I,"order":A,"canonical_ir_hex":S},{}),
 "h26_reedit":({"ok":B,"error":I,"node":I},{"order":A,"canonical_ir_hex":S,"changed":A,"invalidated":A}),
 "h27_route":({"ok":B,"graph_sha256":S,"graph":S,"route":S,"mode":S,"seed":I,"size":[N,"null"],"profile":S,
              "memory_measured":B,"model_stages":A,"inference_backend":S,"preview_backend":S,"live_generation":B,"model_loaded":B},{}),
 "h27_retrieve":({"ok":B,"results":A},{}),
 "h27_device":({"cpu":B,"amd_d3d12":[B,"null"],"npu_dxcore":[B,"null"],"probe":S,"inference":S,
                 **{k:[I,"null"] for k in r.PROBE_COUNTERS}},{}),
}

def output_schema(name):
    required,optional=FIELDS[name]
    return {"type":"object","properties":{k:{"type":v} for k,v in {**required,**optional}.items()},
            "required":list(required),"additionalProperties":False}

def validate_output(name,data):
    import json
    # Canonicalize tuples as arrays and reject non-finite JSON anywhere.
    value=json.loads(json.dumps(data,ensure_ascii=True,allow_nan=False))
    schema=output_schema(name)
    if type(value) is not dict or not set(schema["required"])<=set(value)<=set(schema["properties"]):
        raise ValueError("MCP output fields")
    types={I:(int,),S:(str,),B:(bool,),A:(list,),O:(dict,),N:(int,float),"null":(type(None),)}
    for k,v in value.items():
        allowed=schema["properties"][k]["type"]
        if type(allowed) is str:allowed=[allowed]
        if not any(type(v) in types[t] for t in allowed):raise ValueError("MCP output type")
    return value
