"""Optional compact read-only tool discovery. Standard tools/list remains intact."""
import hashlib
import json
from collections import Counter
import h26_tools as h26

NAME = "h28_tool_profile"
GROUPS = {
    "core": ("master_status", "motion_cue", "h26_math", "h26_memory", "h26_graph",
             "h26_reedit", "h27_route", "h27_device", NAME),
    "study": ("study_summary", "search_lessons", "get_lesson", "engine_lessons",
              "research_module", "mtb_research_search", "h27_retrieve"),
    "preview": ("preview_engine", "local_prop_preview"),
    "evaluation": ("evaluate_engines",),
}
SCHEMA = h26.obj({"group": h26.enum(["all", *GROUPS]),
                  "detail": h26.enum(["names", "schemas"]),
                  "cursor": h26.integer(1000),
                  "max_bytes": h26.integer(32768, 1024)})
PROPS = {"ok":"boolean", "group":"string", "detail":"string", "catalog_sha256":"string",
         "total":"integer", "items":"array", "next_cursor":["integer","null"],
         "required_bytes":"integer"}
_catalog = ()
_digest = None

def canonical(x):
    return json.dumps(x, ensure_ascii=True, allow_nan=False, sort_keys=True,
                      separators=(",", ":")).encode("ascii")

def schemas():
    return [{"name": NAME, "description": "Optional bounded tool discovery by group; use names for compact prompts.",
             "inputSchema": SCHEMA, "annotations": {"readOnlyHint": True,
             "destructiveHint": False,"idempotentHint": True,"openWorldHint": False}}]

def output_schema():
    return {"type":"object", "properties":{k:{"type":v} for k,v in PROPS.items()},
            "required":list(PROPS),"additionalProperties":False}

def freeze(tools):
    global _catalog, _digest
    names = [x["name"] for x in tools]
    if Counter(names) != Counter(n for group in GROUPS.values() for n in group):
        raise ValueError("Tool group inventory mismatch")
    _catalog = tuple(tools)  # existing definitions; no second complete schema bank
    _digest = hashlib.sha256(canonical(tools)).hexdigest()

def call(args):
    h26.validate(args, SCHEMA)
    if _digest is None:
        raise RuntimeError("Tool catalog not initialized")
    group, detail = args["group"], args["detail"]
    selected = [x for x in _catalog if group == "all" or x["name"] in GROUPS[group]]
    cursor, cap = args["cursor"], args["max_bytes"]
    if cursor > len(selected):
        raise ValueError("Invalid tool page cursor")
    page = dict(ok=True, group=group, detail=detail, catalog_sha256=_digest,
                total=len(selected),items=[],next_cursor=None,required_bytes=0)
    for i in range(cursor,len(selected)):
        item = {"name":selected[i]["name"]} if detail == "names" else selected[i]
        candidate = {**page,"items":[*page["items"],item],
                     "next_cursor":i+1 if i+1 < len(selected) else None}
        size = len(canonical(candidate))
        if size > cap:
            if not page["items"]:
                page.update(ok=False,required_bytes=size,next_cursor=None)
            break
        page = candidate
    # JSON round-trip makes schema-references returned to callers independent.
    return json.loads(canonical(page))

def validate_output(data):
    value = json.loads(canonical(data))
    if type(value) is not dict or set(value) != set(PROPS):
        raise ValueError("Tool page fields")
    types = {"boolean":bool,"string":str,"array":list,"integer":int,"null":type(None)}
    for k,v in value.items():
        choices = PROPS[k] if isinstance(PROPS[k],list) else [PROPS[k]]
        if type(v) not in [types[t] for t in choices]:
            raise ValueError("Tool page field type")
    return value
