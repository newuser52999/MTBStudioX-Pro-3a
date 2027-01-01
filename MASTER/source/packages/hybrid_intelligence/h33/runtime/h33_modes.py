"""H3.3 comparison/routing; reuse H3.2 registry and H2.5 exact maths.
Untrusted proposals are data only; explicit build commands are separate."""
import http.client,json,math,time,subprocess,os
from pathlib import Path
from functools import lru_cache
from decimal import Decimal,localcontext,DecimalException
from h32_modes import Modes as Base,MAX_PER_COMPARE,MAX_PROMPT,parse,result_row,unique
from engine5 import ROUTES,_verify_worker
import h27_runtime as h27
import h26_tools as h26
import h33_online as online
import h33_studio as studio

TASKS=("text","math","engine","app","web")
TOL=Decimal("1e-13")

def validate_engine_plan(route,obj):
    if (route not in ROUTES or type(obj)!=dict or not {"route","seed","brief"}<=set(obj)<= {"route","seed","brief","size"} or obj["route"]!=route):raise ValueError("Invalid engine plan")
    if type(obj["brief"])!=str or len(obj["brief"])>256 or obj["brief"].startswith("--") or any(ord(c)<32 for c in obj["brief"]):raise ValueError("Invalid engine brief")
    if "size" in obj and (route!="character" or type(obj["size"]) not in (float,int) or not 0<=obj["size"]<=1):raise ValueError("Invalid character size")
    if type(obj["seed"]) is not int or not 0<=obj["seed"]<=0xffffffff:raise ValueError("Invalid seed")
    return obj

@lru_cache(maxsize=64)
def _native_recipe(worker,identity,route,brief):
    r=subprocess.run([worker,"--validate-plan",route,brief],stdin=subprocess.DEVNULL,capture_output=True,timeout=10,check=False)
    if r.returncode!=0 or r.stdout.strip()!=b"H3.1 plan valid":
        return False
    return True

def validate_native_recipe(worker,route,brief):
    binary=Path(worker).resolve(strict=True)
    _verify_worker(binary)
    st=binary.stat()
    if not _native_recipe(str(binary),(st.st_size,st.st_mtime_ns,st.st_ctime_ns,st.st_ino),route,brief):
        raise ValueError("H3.1 native recipe rejected")

def engine_plan(route,obj,profile="compact",mode="hybrid",worker=None):
    validate_engine_plan(route,obj)
    worker=worker or Path(__file__).resolve().parent/"host"/("Release/mtb_generate.exe" if os.name=="nt" else "mtb_generate")
    validate_native_recipe(worker,route,obj["brief"])
    receipt=h27.engine_graph(route,mode,obj["seed"],profile,obj.get("size"),obj["brief"])
    return receipt["graph_sha256"]

def math_prompt(spec):
    if type(spec)!=dict or not {"operation","a"}<=set(spec)<={"operation","a","b"}:
        raise ValueError("Math needs operation, a and optional b")
    args=dict(spec,tier="exact",realtime=False,allow_offline_exact=True,relative_tolerance=1e-13)
    h26.encode("h26_math",args)
    if not spec["a"] or len(spec["a"])>64:raise ValueError("Comparison uses one to 64 operands")
    p="Evaluate the specified binary64 operands (do not round intermediate sums). Return ONLY a JSON object with numeric value field. "+json.dumps(spec,ensure_ascii=True,allow_nan=False,separators=(",",":"))
    return p,args

def exact_reference(args):
    r=h26.call("h26_math",args)
    if not r.get("ok") or r.get("tier")!=2 or not all(type(r.get(k)) in (int,float) and math.isfinite(r[k]) for k in ("hi","lo")):raise ValueError("Exact native reference unavailable")
    with localcontext() as ctx:
        ctx.prec=96
        return Decimal.from_float(float(r["hi"]))+Decimal.from_float(float(r["lo"]))

def native_answer(ref):
    # JSON number without binary64 rounding; DD hi+lo carried in decimal.
    return '{"value":'+str(ref)+'}'

def math_score(text,ref):
    def number(x):
        if len(x)>128:raise ValueError("Number too long")
        v=Decimal(x)
        if not v.is_finite() or abs(v.adjusted())>500:raise ValueError("Number outside comparison range")
        return v
    row=json.loads(text,parse_float=number,parse_int=number,parse_constant=number,object_pairs_hook=unique)
    if type(row)!=dict or set(row)!={"value"} or not isinstance(row["value"],Decimal):raise ValueError("Expected only numeric value")
    with localcontext() as ctx:
        ctx.prec=96
        error=abs(row["value"]-ref)
        if ref==0:
            return error==0,error
        rel=error/abs(ref)
        return rel<=TOL,rel

class Modes(Base):
    def status(self):
        s=super().status()
        s.update(design="H3.3",online_transport="explicit_prompt_only",
            configured_online=[p for p in online.SPECS if online.available(p)],
            studio_expansions={"App":"checklist template","Web":"static website template"},
            selection="typed contract or exact numerical reference; no universal quality ranking")
        return s

    def best(self,request,local_candidate,auto_local,profile="compact",remote_candidate=None,worker=None):
        if type(request)!=dict or not {"task"}<=set(request)<={"task","providers","prompt","math","route","send_prompt"}:raise ValueError("Invalid best-model request")
        remote_candidate=remote_candidate or online.request
        ref=None
        task=request["task"]
        if task not in TASKS:raise ValueError("Unknown task")
        consent=request.get("send_prompt",False)
        if type(consent)!=bool:raise ValueError("send_prompt must be boolean")
        if task=="math":
            if "prompt" in request or "route" in request:raise ValueError("Math uses typed operands only")
            question,args=math_prompt(request.get("math"));ref=None
        else:
            if "math" in request or ("route" in request)!=(task=="engine"):raise ValueError("Unexpected task fields")
            prompt=request.get("prompt")
            if type(prompt)!=str or not prompt.strip():raise ValueError("Missing prompt")
            if task=="engine":
                route=request["route"]
                if route not in ROUTES:raise ValueError("Unknown engine route")
                grammar={
                    "character":"brief must be empty; choose optional size 0..1 from the owner's request",
                    "shape":"brief must be empty; choose seed only",
                    "text3d":"brief must use one of low/medium/high, one soft/neutral/dramatic, one calm/steady/energetic, and one block/rock/lathe",
                    "asset":"brief must use one of low/medium/high, one soft/neutral/dramatic, one calm/steady/energetic, one block/rock/lathe, and one stone/metal/wood/fabric",
                    "stage":"brief must use one of low/medium/high, one soft/neutral/dramatic, one calm/steady/energetic; optional rooms",
                    "video":"brief must use one of low/medium/high, one soft/neutral/dramatic, one calm/steady/energetic; optional loop",
                    "movie":"brief must use one of low/medium/high, one soft/neutral/dramatic, one calm/steady/energetic; optional sequence",
                    "music":"brief must use one of low/medium/high, one soft/neutral/dramatic, one calm/steady/energetic; optional instrumental and major/minor"
                }[route]
                question=f"Return ONLY JSON with route '{route}', integer seed 0..4294967295, and brief. {grammar}. Owner brief: "+prompt
                if len(prompt)>256:raise ValueError("Shorten the engine brief")
            elif task in ("app","web"):
                if len(prompt.encode("utf8"))>1000:raise ValueError("Shorten the studio brief")
                question="Return ONLY JSON with title (max 80 bytes), description (max 1000 bytes), and items (1 to 12 unique plain-text strings, max 160 bytes each). Design a "+task+" template. Owner brief: "+prompt
            else:question=prompt
        if len(question.encode("utf8"))>MAX_PROMPT:raise ValueError("Request exceeds prompt limit")
        names=request.get("providers")
        if names is None:
            if self.mode=="online":raise ValueError("Explicitly name online providers and approve prompt sharing")
            if consent:raise ValueError("Explicitly name providers for online sharing")
            # Only local providers considered for automatic routing; no
            # remote dispatch by default in Mixed. Exact maths prefers native.
            names=auto_local(task)[:MAX_PER_COMPARE]
        selected,question=self.prepare(dict(providers=names,prompt=question))
        if task=="math":
            ref=exact_reference(args)
        rows=[];seen={};scores={};proposals={};network_attempts=[]
        for row in selected:
            pid=row["id"];t=time.monotonic()
            if row["kind"]=="online" and (not consent or not online.available(pid)):
                rows.append(result_row(row,"consent_required" if online.available(pid) else "not_connected"));continue
            try:
                if row["kind"]=="online":
                    network_attempts.append(pid)
                    value=remote_candidate(pid,question,True)
                elif row["kind"]=="native" and task=="math":value=native_answer(ref)
                elif row["kind"]=="native" and task=="engine":
                    # Native generator accepts only its original recipe grammar.
                    # If arbitrary text cannot be represented, propose defaults
                    # instead of falsely claiming a semantic interpretation.
                    candidate=prompt
                    fallback=False
                    try:
                        validate_native_recipe(worker or Path(__file__).resolve().parent/"host"/("Release/mtb_generate.exe" if os.name=="nt" else "mtb_generate"),route,candidate)
                    except ValueError:candidate="";fallback=True
                    value=json.dumps(dict(route=route,seed=42,brief=candidate),ensure_ascii=True)
                elif row["kind"]=="native" and task in ("app","web"):
                    value=json.dumps(studio.native_spec(task,prompt),ensure_ascii=True)
                else:value=local_candidate(row,question)
                if not isinstance(value,str) or not value.strip():raise ValueError("Empty response")
                item=result_row(row,"candidate",value)
                item["elapsed_ms"]=round((time.monotonic()-t)*1000,3)
                proposal=None
                if task!="text" and not item["clipped"]:
                    try:
                        if task=="math":
                            passed,error=math_score(value,ref)
                            item.update(verified=passed,error_metric=str(error),check="absolute if zero, otherwise relative")
                            if passed:scores[pid]=(error,item["elapsed_ms"],pid)
                        elif task=="engine":
                            proposal=parse(value)
                            graph=engine_plan(route,proposal,profile,worker=worker)
                            item.update(verified=True,graph_sha256=graph,check="V9 graph and H3.1 native recipe; not artistic quality")
                            if row["kind"]=="native":item["default_recipe"]=fallback
                            scores[pid]=(int(row["kind"]=="native"),item["elapsed_ms"],pid)
                        else:
                            proposal=studio.validate(task,parse(value))
                            item.update(verified=True,check="studio template schema only")
                            scores[pid]=(int(row["kind"]=="native"),item["elapsed_ms"],pid)
                        if proposal is not None:proposals[pid]=proposal
                    except (ValueError,TypeError,RuntimeError,DecimalException,OSError,OverflowError):
                        item["check"]="invalid structured result"
                if item["sha256"] in seen:
                    item["same_as"]=seen[item["sha256"]];item["text"]=""
                else:seen[item["sha256"]]=pid
            except (ValueError,RuntimeError,TypeError,KeyError,OSError,MemoryError,TimeoutError,http.client.HTTPException,OverflowError) as exc:
                item=result_row(row,"unavailable");item["reason"]=type(exc).__name__
            rows.append(item)
        winner=min(scores,key=scores.get) if scores else None
        return dict(mode=self.mode,task=task,results=rows,selected_provider=winner,
                    selection_basis="minimum verified numerical error, then measured candidate elapsed time" if task=="math" else "valid typed contract; prefer a model proposal over the native template, then measured candidate elapsed time" if task!="text" else "free-form content has no independent quality oracle",
                    reference=str(ref) if ref is not None else None,
                    proposal=proposals.get(winner),network_attempted=network_attempts,
                    recommended_text_provider=next((r["provider"] for r in rows if r["status"]=="candidate"),None) if task=="text" else None,
                    auto_learning=False,auto_merge=False,auto_execute=False)
