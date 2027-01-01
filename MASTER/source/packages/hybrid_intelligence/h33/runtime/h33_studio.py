"""Small native App/Web Studio companion. Immutable, content-addressed specs.
Not a new MASTER Project.mtb serializer. Export only owner-entered typed data.
No generated code is executed; no arbitrary input paths or remote resources."""
from pathlib import Path
import hashlib,html,json,os,re,tempfile
from h32_modes import parse

HEX=re.compile(r"[0-9a-f]{64}\Z")

def canonical(obj):
    return (json.dumps(obj,ensure_ascii=True,sort_keys=True,separators=(",",":"),allow_nan=False)+"\n").encode("ascii")

def digest(data):return hashlib.sha256(data).hexdigest()

def text(value,limit):
    if type(value)!=str or not value.strip() or len(value.encode("utf8"))>limit or any(ord(c)<32 for c in value):raise ValueError("Invalid studio text")
    return value

def validate(kind,spec):
    if kind not in ("app","web") or type(spec)!=dict or set(spec)!={"title","description","items"}:raise ValueError("Use title, description and items")
    text(spec["title"],80);text(spec["description"],1000)
    if type(spec["items"])!=list or not 1<=len(spec["items"])<=12:raise ValueError("Use one to twelve items")
    for item in spec["items"]:text(item,160)
    if len(set(spec["items"]))!=len(spec["items"]):raise ValueError("Duplicate items")
    return spec

def native_spec(kind,prompt):
    title="New "+("Desktop App" if kind=="app" else "Website")
    return validate(kind,{"title":title,"description":text(prompt,1000),"items":["Getting started"]})

def render(kind,spec):
    validate(kind,spec)
    if kind=="web":
        t,d=html.escape(spec["title"]),html.escape(spec["description"])
        items="".join("<li>"+html.escape(x)+"</li>" for x in spec["items"])
        return "index.html",("""<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>"""+t+"""</title><style>body{margin:0;background:#f4f5f7;color:#182134;font:18px system-ui,sans-serif}main{max-width:760px;margin:auto;padding:48px 24px}section{background:white;border:1px solid #d7dde5;padding:24px;border-radius:16px}li{margin:12px 0}h1{font-size:clamp(2rem,5vw,3rem)}</style></head><body><main><h1>"""+t+"</h1><p>"+d+"</p><section><ul>"+items+"</ul></section></main></body></html>\n").encode("utf8")
    # repr of owner data stays a literal, never a code fragment or command.
    return "app.py",("""import tkinter as tk
from tkinter import ttk

SPEC = """+repr(spec)+"""

def main():
    root = tk.Tk()
    root.title(SPEC["title"])
    root.geometry("640x480")
    frame = ttk.Frame(root, padding=24)
    frame.pack(fill="both", expand=True)
    ttk.Label(frame, text=SPEC["title"], font=("TkDefaultFont", 18)).pack(anchor="w")
    ttk.Label(frame, text=SPEC["description"], wraplength=560).pack(anchor="w", pady=12)
    states = [tk.BooleanVar(value=False) for _ in SPEC["items"]]
    for item, state in zip(SPEC["items"], states):
        ttk.Checkbutton(frame, text=item, variable=state).pack(anchor="w", pady=4)
    ttk.Button(frame, text="Reset", command=lambda: [v.set(False) for v in states]).pack(anchor="w", pady=12)
    root.mainloop()

if __name__ == "__main__":
    main()
""").encode("utf8")

class Store:
    def __init__(self,root):
        self.root=Path(root)
    def directory(self,name):
        if self.root.is_symlink():raise ValueError("Studio root must not be a link")
        self.root.mkdir(parents=True,exist_ok=True,mode=0o700)
        dest=self.root/name
        if dest.is_symlink():raise ValueError("Studio directory must not be a link")
        dest.mkdir(exist_ok=True,mode=0o700)
        return dest
    def put(self,category,obj):
        data=canonical(obj); key=digest(data)
        p=self.directory(category)/(key+".json")
        if p.is_symlink():raise ValueError("Linked studio object")
        # Atomic publish. Identical content is reused even across clones.
        if p.exists():
            if p.read_bytes()!=data:raise ValueError("Existing object hash mismatch")
            return key
        fd,tmp=tempfile.mkstemp(prefix=".studio-",dir=p.parent)
        try:
            with os.fdopen(fd,"wb") as f:f.write(data);f.flush();os.fsync(f.fileno())
            # Atomic hardlink publishes only if a concurrent writer has not won.
            try:os.link(tmp,p)
            except FileExistsError:
                if p.is_symlink() or p.read_bytes()!=data:raise ValueError("Concurrent studio object mismatch")
        finally:os.unlink(tmp)
        return key
    def get(self,category,key):
        if type(key)!=str or not HEX.fullmatch(key):raise ValueError("Invalid studio ID")
        p=self.directory(category)/(key+".json")
        if p.is_symlink() or not p.is_file() or p.stat().st_size>16384:raise ValueError("Studio object unavailable")
        data=p.read_bytes()
        if digest(data)!=key:raise ValueError("Studio object hash mismatch")
        return parse(data.decode("ascii"))
    def open(self,project):
        record=self.get("revisions",project)
        if (type(record)!=dict or set(record)!={"schema","kind","content","parent","workflow","nonce"} or record["schema"]!="mtb-studio-companion-v1" or record["workflow"] not in ("Create","ReCreate","ReEdit","Clone")):raise ValueError("Studio record schema")
        content=self.get("specs",record["content"])
        if type(content)!=dict or set(content)!={"kind","spec"} or content["kind"]!=record["kind"]:raise ValueError("Studio kind mismatch")
        spec=validate(record["kind"],content["spec"])
        return dict(project=project,record=record,spec=spec)
    def save(self,kind,spec,workflow,parent=None):
        spec=validate(kind,spec)
        content=self.put("specs",dict(kind=kind,spec=spec))
        # Distinct project revisions, same reusable payload; UUID metadata only.
        import uuid
        record=dict(schema="mtb-studio-companion-v1",kind=kind,content=content,parent=parent,workflow=workflow,nonce=uuid.uuid4().hex)
        return self.open(self.put("revisions",record))
    def action(self,r):
        if type(r)!=dict:raise ValueError("Expected studio request object")
        action=r.get("action")
        if action=="create" and set(r)=={"action","kind","spec"}:return self.save(r["kind"],r["spec"],"Create")
        if action=="reedit" and set(r)=={"action","project","changes"}:
            old=self.open(r["project"]); changes=r["changes"]
            if type(changes)!=dict or not changes or not set(changes)<=set(old["spec"]):raise ValueError("Use a non-empty subset of spec fields")
            return self.save(old["record"]["kind"],dict(old["spec"],**changes),"ReEdit",r["project"])
        if set(r)!={"action","project"}:raise ValueError("Invalid studio action fields")
        old=self.open(r["project"])
        if action=="reopen":return old
        kind,spec=old["record"]["kind"],old["spec"]
        if action in ("recreate","clone"):
            return self.save(kind,spec,{"recreate":"ReCreate","clone":"Clone"}[action],r["project"])
        if action=="export":
            name,data=render(kind,spec)
            dest=self.directory("exports")/old["project"]
            if dest.is_symlink():raise ValueError("Linked export directory")
            dest.mkdir(exist_ok=True)
            p=dest/name
            if p.is_symlink():raise ValueError("Linked export file")
            if p.exists():
                if p.read_bytes()!=data:raise ValueError("Export mismatch; original left untouched")
            else:
                fd,tmp=tempfile.mkstemp(prefix=".export-",dir=dest)
                try:
                    with os.fdopen(fd,"wb") as f:f.write(data);f.flush();os.fsync(f.fileno())
                    try:os.link(tmp,p)
                    except FileExistsError:
                        if p.is_symlink() or p.read_bytes()!=data:raise ValueError("Concurrent export mismatch")
                finally:os.unlink(tmp)
            return dict(project=old["project"],kind=kind,export=str(p),sha256=digest(data),executed=False)
        raise ValueError("Select create, reopen, reedit, recreate, clone or export")
