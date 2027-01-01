"""Private desktop build/test controller. Fixed verified H3.3 source and
targets only. No shell, remote commands, code edits, merges or model execution."""
from pathlib import Path
import hashlib,json,os,re,shutil,signal,subprocess,sys,tempfile,threading,time
import xml.etree.ElementTree as ET
from h29_process import launch,LaunchCleanupError
from engine5 import ROUTES,MODES,generate

ROOT=Path(__file__).resolve().parent
LOCK_SHA="51220310e09aac6d71f9dfc280c0ec5d0248870666f65bf667bbec63b9b162a5"
TEST_PATTERN=r"^Master_V([3-9]|[1-3][0-9]|40)_"
LOG_LIMIT=32*1024*1024
class BuildError(RuntimeError):pass
class Stopped(BuildError):pass
class CleanupBlocked(BuildError):pass

def sha(p):
    with Path(p).open("rb") as f:return hashlib.file_digest(f,"sha256").hexdigest()

def plain(root,rel):
    p=root
    for part in Path(rel).parts:
        if part in ("..",".") or Path(part).is_absolute():raise BuildError("Invalid inventory path")
        p=p/part
        if p.is_symlink() or (hasattr(p,"is_junction") and p.is_junction()):raise BuildError("Linked path rejected")
    return p

def check_inventory(root,entries):
    for rel,digest in entries.items():
        p=plain(root,rel)
        if not p.is_file() or sha(p)!=digest:raise BuildError("Verified input mismatch: "+rel)

def atomic_json(path,data):
    raw=(json.dumps(data,sort_keys=True,ensure_ascii=True,allow_nan=False)+"\n").encode()
    fd,tmp=tempfile.mkstemp(prefix=".receipt-",dir=path.parent)
    try:
        with os.fdopen(fd,"wb") as f:f.write(raw);f.flush();os.fsync(f.fileno())
        os.replace(tmp,path)
    finally:
        if os.path.exists(tmp):os.unlink(tmp)

def child_env():
    env=os.environ.copy()
    for name in ("OPENAI_API_KEY","ANTHROPIC_API_KEY","GEMINI_API_KEY","DEEPSEEK_API_KEY","GITHUB_TOKEN","GH_TOKEN"):
        env.pop(name,None)
    env["QT_QPA_PLATFORM"]="offscreen";env["PYTHONDONTWRITEBYTECODE"]="1"
    return env

def run_job(args,directory,log,cancel,timeout):
    if cancel.is_set():raise Stopped("Owner stopped the operation")
    proc=job=None
    with log.open("xb") as out:
        try:
            try:proc,job=launch(list(map(str,args)),child_env(),stdout=out,cwd=directory,isolated=True)
            except LaunchCleanupError as e:
                proc,job=e.proc,e.job
                raise CleanupBlocked("Build process cleanup unconfirmed; inspect before retrying") from e
            start=time.monotonic()
            while proc.poll() is None:
                if cancel.wait(.1):raise Stopped("Owner stopped the operation")
                if time.monotonic()-start>timeout:raise BuildError("Job timeout")
                if log.stat().st_size>LOG_LIMIT:raise BuildError("Log capacity exceeded")
            if cancel.is_set():raise Stopped("Owner stopped the operation")
            if proc.returncode:raise BuildError("Process returned "+str(proc.returncode))
            if log.stat().st_size>LOG_LIMIT:raise BuildError("Log capacity exceeded")
        finally:
            try:
                if job is not None:job.drain()
                elif proc is not None and os.name!="nt":
                    # Only this privately launched process group.
                    try:os.killpg(proc.pid,signal.SIGKILL)
                    except ProcessLookupError:pass
                if proc is not None:proc.wait(timeout=10)
            except (OSError,RuntimeError,TimeoutError,subprocess.SubprocessError) as e:
                raise CleanupBlocked("Build process cleanup unconfirmed; inspect before retrying") from e

def exact_test_report(path):
    root=ET.parse(path).getroot()
    cases=root.findall(".//testcase")
    ids=set()
    for t in cases:
        m=re.match(r"Master_V(\d+)_",t.get("name",""))
        if not m or t.get("status","run")!="run" or t.find("failure") is not None or t.find("skipped") is not None or t.find("error") is not None:raise BuildError("Incomplete CTest result")
        ids.add(int(m.group(1)))
    if len(cases)!=38 or ids!=set(range(3,41)):raise BuildError("Unexpected CTest inventory")
    return len(cases)

def matrix(worker,profile_root):
    # Reuse the same generator adapter; run sequentially on the approved UMA
    # budget. No persistent projects or duplicate weights in the test.
    weights=profile_root/"MASTER280/AI4/shadow/PrivateAI/VerifiedWeights"
    before={p.name:sha(p) for p in weights.iterdir() if p.is_file()}
    count=0
    with tempfile.TemporaryDirectory(prefix="mtb-h34-matrix-") as td:
        for profile in ("compact","advanced"):
            for mode in MODES:
                for route in ROUTES:
                    result=generate(worker,weights,Path(td),route,mode,seed=42,profile=profile)
                    if not result["ok"] or result["fallback"] or result["h30_math"]["rejected"]:raise BuildError("Engine test failed: "+route)
                    count+=1
                    print(json.dumps(dict(route=route,profile=profile,mode=mode,ok=True,maths=result["h30_math"])),flush=True)
                    # Remove only this test's own temporary output.
                    shutil.rmtree(Path(result["project"]).parent)
    if before!={p.name:sha(p) for p in weights.iterdir() if p.is_file()}:raise BuildError("Weight identity changed")
    print(json.dumps({"passed":count,"weight_hashes_unchanged":True}),flush=True)

class Desk:
    def __init__(self,stage=ROOT,package=None,cancel=None):
        self.stage=Path(stage).resolve()
        self.package=Path(package).resolve() if package else None
        self.cancel=cancel if cancel is not None else threading.Event()
        self.root=self.stage/"host-h34"
    def verify(self):
        if not self.package:raise BuildError("Set MTB_H34_PACKAGE to extracted H3.4 ZIP folder")
        p=plain(self.stage,"h34_build_lock.json")
        if sha(p)!=LOCK_SHA:raise BuildError("H3.4 build lock mismatch")
        lock=json.loads(p.read_text(encoding="utf8"))
        check_inventory(self.stage,lock["sources"]);check_inventory(self.stage,lock["weights"])
        check_inventory(self.package,lock["package_dependencies"])
        source=self.stage/"MASTER280/Source"
        actual={p.relative_to(self.stage).as_posix() for p in source.rglob("*") if p.is_file()}
        expected={k for k in lock["sources"] if k.startswith("MASTER280/Source/")}
        if actual!=expected:raise BuildError("Unexpected source inventory; no build executed")
        return lock
    def status(self):
        p=self.root/"latest.json"
        if not p.exists():return {"state":"not_built","source":"private H3.3 stage","maths":"H3.1"}
        if self.root.is_symlink() or p.is_symlink():raise BuildError("Linked build receipt")
        r=json.loads(p.read_text(encoding="utf8"))
        return r
    def _binary(self,build,name):
        return build/("Release/"+name+".exe" if os.name=="nt" else name)
    def _build(self,r):
        build=Path(tempfile.mkdtemp(prefix="build-",dir=self.root))
        r["build"]=build.name
        source=self.stage/"MASTER280/Source/integrations/Master"
        hook=self.package/"packages/hybrid_intelligence/h30/integration/master_math.cmake"
        cmake=shutil.which("cmake")
        if not cmake:raise BuildError("CMake not installed")
        opts=[cmake,"-S",source,"-B",build,"-DMTB_SAVE_FULL=OFF","-DMTB_STUDIO_DESKTOP=OFF",
              "-DFETCHCONTENT_FULLY_DISCONNECTED=ON","-DCMAKE_BUILD_TYPE=Release",
              "-DMTB_H30_PACKAGE="+str(self.package),"-DCMAKE_PROJECT_MTBMaster_INCLUDE="+str(hook)]
        if os.name=="nt":opts.extend(["-G","Visual Studio 18 2026","-A","x64"])
        r["phase"]="configure"
        run_job(opts,self.stage,build/"configure.log",self.cancel,300)
        r["phase"]="compile"
        run_job([cmake,"--build",build,"--config","Release","--target","mtb_generate","master_check","--parallel","2"],self.stage,build/"compile.log",self.cancel,1800)
        worker=self._binary(build,"mtb_generate");check=self._binary(build,"master_check")
        r.update(worker_sha256=sha(worker),check_sha256=sha(check))
        run_job([worker,"--math-version"],self.stage,build/"math-version.log",self.cancel,10)
        if (build/"math-version.log").read_text().strip()!="H3.1":raise BuildError("Native worker version mismatch")
        r.update(state="built",phase="complete")
    def _test(self,r):
        name=r.get("build","")
        if not re.fullmatch(r"build-[A-Za-z0-9_\-]+",name):raise BuildError("Build first")
        build=plain(self.root,name)
        worker=self._binary(build,"mtb_generate");check=self._binary(build,"master_check")
        if not worker.is_file() or not check.is_file() or sha(worker)!=r.get("worker_sha256") or sha(check)!=r.get("check_sha256"):raise BuildError("Build receipt or binaries differ; build again")
        logs=Path(tempfile.mkdtemp(prefix="test-",dir=build))
        r.update(phase="ctest",test_run=logs.name)
        ctest=shutil.which("ctest")
        if not ctest:raise BuildError("CTest not installed")
        report=logs/"ctest.xml"
        run_job([ctest,"--test-dir",build,"-C","Release","-R",TEST_PATTERN,"--output-on-failure","--no-tests=error","--output-junit",report],self.stage,logs/"ctest.log",self.cancel,1200)
        r["ctest_passed"]=exact_test_report(report)
        r["phase"]="engine_matrix"
        run_job([sys.executable,"-B",str(Path(__file__).resolve()),"--matrix",str(worker)],self.stage,logs/"engines.jsonl",self.cancel,1200)
        lines=(logs/"engines.jsonl").read_text(encoding="utf8").splitlines()
        rows=[json.loads(s) for s in lines]
        combos={(v["route"],v["mode"],v["profile"]) for v in rows[:-1] if v.get("ok") is True}
        if len(rows)!=49 or combos!={(a,b,c) for a in ROUTES for b in MODES for c in ("compact","advanced")} or rows[-1]!={"passed":48,"weight_hashes_unchanged":True}:raise BuildError("Engine matrix receipt mismatch")
        r.update(engine_cases_passed=48,state="verified",phase="complete")
    def verified_worker(self):
        r=self.status()
        if r.get("state")!="verified" or r.get("source_lock")!=LOCK_SHA or r.get("platform")!=sys.platform or r.get("ctest_passed")!=38 or r.get("engine_cases_passed")!=48:return None
        self.verify()
        if not re.fullmatch(r"build-[A-Za-z0-9_\-]+",r.get("build","")):raise BuildError("Invalid build receipt")
        build=plain(self.root,r["build"]);worker=self._binary(build,"mtb_generate")
        if not worker.is_file() or sha(worker)!=r.get("worker_sha256"):raise BuildError("Verified worker changed")
        return worker
    def execute(self,action):
        if action not in ("build","test","fix","start"):raise ValueError("Unknown build operation")
        if self.root.is_symlink():raise BuildError("Linked build directory")
        self.root.mkdir(exist_ok=True)
        lock=self.root/"busy.lock"
        try:fd=os.open(lock,os.O_CREAT|os.O_EXCL|os.O_WRONLY,0o600)
        except FileExistsError as e:raise BuildError("Another build is active or an abandoned lock needs owner review") from e
        os.close(fd)
        r={"action":action,"state":"failed","phase":"preflight","maths":"H3.1","source_lock":LOCK_SHA,"platform":sys.platform}
        cleanup_blocked=False
        try:
            self.verify()
            if self.cancel.is_set():raise Stopped("Owner stopped the operation")
            if action=="test":
                prev=self.status()
                if prev.get("state") not in ("built","verified","failed","stopped") or not prev.get("worker_sha256"):raise BuildError("Build first")
                for k in ("build","worker_sha256","check_sha256"):r[k]=prev[k]
                self._test(r)
            else:
                # All rebuilds enter a fresh cache. FIX never patches source or
                # suppresses compiler diagnostics; it recovers cache isolation.
                self._build(r)
                if action in ("start","fix"):self._test(r)
            self.verify()
        except CleanupBlocked as e:
            cleanup_blocked=True;r.update(state="cleanup_unconfirmed",error=str(e))
        except Stopped as e:r.update(state="stopped",error=str(e))
        except (BuildError,OSError,ValueError,ET.ParseError,KeyError,subprocess.SubprocessError) as e:r.update(state="failed",error=str(e)[:350])
        finally:
            try:
                atomic_json(self.root/"latest.json",r)
                if r.get("build"):
                    target=plain(self.root,r["build"])
                    if target.is_dir():
                        # Unique operation receipt, retained even after repeated tests.
                        receipt=target/("receipt-"+str(time.time_ns())+".json")
                        atomic_json(receipt,r)
            finally:
                if not cleanup_blocked:lock.unlink()
        return r

if __name__=="__main__":
    if len(sys.argv)==3 and sys.argv[1]=="--matrix":matrix(Path(sys.argv[2]),ROOT)
    else:raise SystemExit("Use the desktop Build Assistant controls")
