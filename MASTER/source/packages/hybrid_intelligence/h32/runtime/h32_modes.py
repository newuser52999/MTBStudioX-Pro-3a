"""MTB AI 5.0 H3.2 design layer. No second inference runtime or remote transport.

Local, Online and Mixed are user-facing provider modes; native/ai/hybrid
remain the internal creator routes. Provider registration stores identifiers
only, never credentials, model weights or imported instructions.
"""
from pathlib import Path
import hashlib,http.client,json,os,re,tempfile
from engine5 import ROUTES
import h27_runtime as h27
MODES=("local","online","mixed")
MAX_PROVIDERS=100
MAX_PER_COMPARE=4
MAX_PROMPT=2400
MAX_RESULT=4096
BUILTINS=(
 {"id":"native","kind":"native","tag":"MTB native retrieval"},
 {"id":"minicpm","kind":"minicpm","tag":"MiniCPM5-2B (existing pinned model)"},
 {"id":"claude","kind":"online","tag":"Claude"},
 {"id":"gemini","kind":"online","tag":"Gemini"},
 {"id":"deepseek","kind":"online","tag":"DeepSeek"},
 {"id":"openai","kind":"online","tag":"OpenAI"},
)
STUDIOS=("Game","3D Asset","Animation","Movie","Simulation","App","Web")
WORKFLOWS=("Create","ReCreate","ReEdit","Clone")
ID=re.compile(r"[a-z][a-z0-9_-]{0,31}\Z")
TAG=re.compile(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,79}:[A-Za-z0-9_.-]{1,80}\Z")
LABEL=re.compile(r"[A-Za-z0-9][A-Za-z0-9 ._()-]{0,79}\Z")

def unique(pairs):
    out={}
    for k,v in pairs:
        if k in out: raise ValueError("Duplicate key in provider request")
        out[k]=v
    return out

def parse(text):
    if not isinstance(text,str) or len(text.encode("utf8"))>32768:raise ValueError("Request too large")
    return json.loads(text,object_pairs_hook=unique)

def checked(row):
    if not isinstance(row,dict) or set(row)!={"id","kind","tag"}:raise ValueError("Use id, kind, tag only")
    ident,kind,tag=row["id"],row["kind"],row["tag"]
    if not isinstance(ident,str) or not ID.fullmatch(ident):raise ValueError("Invalid provider ID")
    if kind not in ("ollama","online") or not isinstance(tag,str):raise ValueError("Register ollama or online metadata only")
    if kind=="ollama":
        if not TAG.fullmatch(tag) or "cloud" in tag.lower():raise ValueError("Select an installed local GGUF tag")
    elif not LABEL.fullmatch(tag):raise ValueError("Online label only; no URL, token or endpoint")
    return dict(id=ident,kind=kind,tag=tag)

class Registry:
    def __init__(self,path):
        self.path=Path(path)
    def custom(self):
        if self.path.is_symlink():raise ValueError("Provider registry must not be a link")
        if not self.path.exists():return []
        if not self.path.is_file() or self.path.stat().st_size>32768:raise ValueError("Invalid provider registry")
        rows=parse(self.path.read_text(encoding="utf8"))
        if not isinstance(rows,list) or len(rows)>MAX_PROVIDERS-len(BUILTINS):raise ValueError("Registry limit")
        result=[checked(r) for r in rows]
        self.validate(result)
        return result
    @staticmethod
    def validate(rows):
        ids=set();tags=set()
        for row in (*BUILTINS,*rows):
            key=(row["kind"],row["tag"].casefold())
            if row["id"] in ids or key in tags:raise ValueError("Provider already registered")
            ids.add(row["id"]);tags.add(key)
    def all(self):
        return [dict(x) for x in BUILTINS]+self.custom()
    def register(self,row,installed):
        row=checked(row)
        if row["kind"]=="ollama" and row["tag"] not in installed:raise ValueError("Model is not in the installed local GGUF inventory")
        lock=self.path.with_suffix(".lock")
        # Multiple companion instances must not overwrite another registration.
        # Exclusive lock is never automatically broken; after a crash owner
        # may inspect/remove an abandoned metadata lock.
        try:lock_fd=os.open(lock,os.O_CREAT|os.O_EXCL|os.O_WRONLY,0o600)
        except FileExistsError as e:raise RuntimeError("Another provider registration is active; check the metadata lock") from e
        try:
            rows=self.custom()
            if len(rows)+len(BUILTINS)>=MAX_PROVIDERS:raise ValueError("100-provider limit reached")
            self.validate(rows+[row])
            data=json.dumps(rows+[row],ensure_ascii=True,indent=2)+"\n"
            if self.path.is_symlink():raise ValueError("Provider registry must not be a link")
            fd,tmp=tempfile.mkstemp(prefix=".providers-",dir=self.path.parent)
            try:
                with os.fdopen(fd,"w",encoding="utf8",newline="\n") as f:
                    f.write(data);f.flush();os.fsync(f.fileno())
                os.replace(tmp,self.path)
            finally:
                if os.path.exists(tmp):os.unlink(tmp)
        finally:
            os.close(lock_fd)
            lock.unlink()
        return row

def result_row(row,state,text=""):
    if not isinstance(text,str):raise ValueError("Expected plain text")
    data=text.encode("utf8")
    return dict(provider=row["id"],kind=row["kind"],status=state,
                text=data[:MAX_RESULT].decode("utf8","ignore"),
                sha256=hashlib.sha256(data).hexdigest() if data else None,
                clipped=len(data)>MAX_RESULT,verified=False)

class Modes:
    def __init__(self,path):
        self.mode="local" # offline startup even after previous online use
        self.registry=Registry(path)
    def select(self,mode):
        if mode not in MODES:raise ValueError("Select local, online or mixed")
        self.mode=mode
        return self.status()
    def status(self):
        return dict(mode=self.mode,online_transport="not_configured",maths="H3.1",
                    profile_limits_bytes={p:h27.cap(p) for p in ("compact","advanced")},
                    engine_routes=list(ROUTES),studios=list(STUDIOS),workflows=list(WORKFLOWS),
                    studio_expansions={"App":"planned","Web":"planned"},
                    max_registered=MAX_PROVIDERS,max_comparison=MAX_PER_COMPARE,
                    local_runtime="existing model5 and ollama5")
    def compare(self,request,local_candidate):
        if not isinstance(request,dict) or set(request)!={"providers","prompt"}:raise ValueError("Use providers and prompt")
        names,question=request["providers"],request["prompt"]
        if not isinstance(names,list) or not 1<=len(names)<=MAX_PER_COMPARE or not all(isinstance(n,str) for n in names):raise ValueError("Select one to four providers per comparison")
        if len(set(names))!=len(names):raise ValueError("Duplicate requested provider")
        if not isinstance(question,str) or not question.strip() or len(question.encode("utf8"))>MAX_PROMPT:raise ValueError("Enter a question up to 2,400 bytes")
        rows={r["id"]:r for r in self.registry.all()}
        if not all(n in rows for n in names):raise ValueError("Unknown provider ID")
        selected=[rows[n] for n in names]
        if self.mode=="local" and any(r["kind"]=="online" for r in selected):raise ValueError("Local AI never dispatches online")
        if self.mode=="online" and any(r["kind"]!="online" for r in selected):raise ValueError("Online AI selects online providers only")
        results=[];seen={}
        for row in selected:
            if row["kind"]=="online":
                item=result_row(row,"not_connected")
            else:
                try:
                    value=local_candidate(row,question)
                    if not isinstance(value,str) or not value.strip():raise ValueError("No candidate returned")
                    item=result_row(row,"candidate",value)
                    if item["sha256"] in seen:
                        item["same_as"]=seen[item["sha256"]];item["text"]=""
                    else:seen[item["sha256"]]=row["id"]
                except (ValueError,RuntimeError,OSError,MemoryError,TimeoutError,http.client.HTTPException) as e:
                    item=result_row(row,"unavailable")
                    item["reason"]=type(e).__name__
            results.append(item)
        return dict(mode=self.mode,results=results,network_sent=False,
                    auto_learning=False,auto_merge=False,quality_winner=None,
                    note="Independent unverified proposals. Review/test before use. No online adapter is configured.")
