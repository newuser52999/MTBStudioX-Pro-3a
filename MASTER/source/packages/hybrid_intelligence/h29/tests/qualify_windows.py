"""Run on an isolated Windows V280/H2.9 stage. No downloads or model conversion.
Optional LLM and ONNX runs require explicit owner-provided local model files.
Provider registration alone is NOT proof of hardware inference.
"""
import argparse, gc, hashlib, io, json, math, os, statistics, subprocess, sys, tempfile, time, zipfile
from pathlib import Path

def sha(path):
    with Path(path).open("rb") as f:return hashlib.file_digest(f,"sha256").hexdigest()

def preview(stage, cpu_only):
    sys.path.insert(0,str(stage/"MASTER280"))
    os.environ.setdefault("QT_QPA_PLATFORM","offscreen")
    from review200 import process
    worker=stage/"host"/("Release/mtb_preview200.exe" if os.name=="nt" else "mtb_preview200")
    frames=[bytes((x*17+y*13+i*31+c*59)%256 if c!=3 else 255
                  for y in range(144) for x in range(256) for c in range(4)) for i in range(8)]
    t=time.perf_counter()
    cpu,ref=process(worker,frames,"cpu")
    report={"cpu_frames":len(ref),"cpu_elapsed_ms":round((time.perf_counter()-t)*1000,3),
            "worker_sha256":sha(worker),"radeon":{"status":"not_run"}}
    if not cpu_only:
        t=time.perf_counter()
        try:
            gpu,outputs=process(worker,frames,"radeon")
            worst=max(abs(a-b) for x,y in zip(ref,outputs) for a,b in zip(x,y))
            if worst>1 or gpu["backend"]!="radeon" or gpu["fallback"] is not None:
                raise ValueError("Radeon parity or identity failed")
            report["radeon"]={"status":"passed","frames":len(outputs),"max_channel_error":worst,
                "elapsed_ms":round((time.perf_counter()-t)*1000,3),"native_receipt":gpu}
        except Exception as exc:
            report["radeon"]={"status":"not_qualified","reason":str(exc)[:180]}
    return report

def llm(model5,args):
    from PIL import Image
    model=model5.Model(args.llama_server,args.gguf,profile=args.profile)
    try:
        begin=time.perf_counter()
        model.switch_for("chat")
        t1=model.runtime_status()
        model.switch_for("maths")
        reuse=model.runtime_status()
        if reuse["loads"]!=t1["loads"]:raise RuntimeError("Same bank reloaded")
        x=io.BytesIO()
        Image.new("RGB",(96,96),(210,30,20)).save(x,format="JPEG")
        caption=model.describe(x.getvalue())
        model.switch_for("chat")
        answer=model.reply("chat","Reply with exactly MTB, without any other words.",{})
        status=model.runtime_status()
        return {"status":"completed","elapsed_ms":round((time.perf_counter()-begin)*1000,3),
                "same_bank_reused":True,"vision_nonempty":bool(caption),
                "text_exact_marker":answer.strip()=="MTB","runtime":status,
                "inference_backend":"cpu","note":"Single small marker and caption, not a general quality benchmark."}
    finally:model.close()

def worker(cfg):
    import numpy as np, onnxruntime as ort
    import onnx
    # Only a self-contained local test model is supported. No external weight
    # references, no downloads, no conversion of the owner's GGUF.
    graph=onnx.load_model(cfg["model"],load_external_data=False)
    def external_tensor(message):
        if isinstance(message,onnx.TensorProto):
            return bool(message.external_data) or message.data_location==onnx.TensorProto.EXTERNAL
        for field,value in message.ListFields():
            if field.type!=field.TYPE_MESSAGE:continue
            repeated=field.is_repeated if hasattr(field,"is_repeated") else field.label==field.LABEL_REPEATED
            if repeated:
                if any(external_tensor(v) for v in value):return True
            elif external_tensor(value):return True
        return False
    if external_tensor(graph):raise ValueError("Qualification requires a self-contained ONNX model")
    del graph
    gc.collect()
    provider=cfg["provider"]
    if provider not in ort.get_available_providers():raise RuntimeError("Requested provider unavailable")
    opts=ort.SessionOptions();opts.enable_profiling=True
    opts.profile_file_prefix=str(Path(cfg["folder"])/"profile")
    t=time.perf_counter()
    if provider=="VitisAIExecutionProvider":
        sess=ort.InferenceSession(cfg["model"],sess_options=opts,providers=[provider],
            provider_options=[{"cache_dir":str(Path(cfg["folder"])/"cache"),"cache_key":cfg["model_sha256"],"target":"X2"}])
    elif provider=="CPUExecutionProvider":
        sess=ort.InferenceSession(cfg["model"],sess_options=opts,providers=[provider])
    else:raise ValueError("Unsupported provider")
    load=round((time.perf_counter()-t)*1000,3)
    with np.load(cfg["inputs"],allow_pickle=False) as z:feeds={k:z[k] for k in z.files}
    if set(feeds)!={x.name for x in sess.get_inputs()}:raise ValueError("Exact model input names required")
    times=[];outputs=None
    for i in range(6):
        t=time.perf_counter();outputs=sess.run(None,feeds)
        if i:times.append((time.perf_counter()-t)*1000)
    trace=Path(sess.end_profiling())
    if trace.stat().st_size>64*1024*1024:raise ValueError("Profile receipt too large")
    events=json.loads(trace.read_text(encoding="utf-8"))
    counts={}
    for event in events:
        if event.get("cat")=="Node" and event.get("name","").endswith("kernel_time"):
            name=event.get("args",{}).get("provider")
            if isinstance(name,str):counts[name]=counts.get(name,0)+1
    if not all(isinstance(x,np.ndarray) and x.dtype.kind in "biuf" for x in outputs):
        raise ValueError("Only numeric tensor outputs supported")
    if sum(x.nbytes for x in outputs)>64*1024*1024:raise ValueError("Qualification output too large")
    np.savez(cfg["outputs"],**{str(i):x for i,x in enumerate(outputs)})
    Path(cfg["report"]).write_text(json.dumps({"registered":sess.get_providers(),
        "kernel_events":counts,"load_ms":load,"median_ms":statistics.median(times),
        "runtime_version":ort.__version__},allow_nan=False),encoding="utf8")

def npu(stage, args, model5):
    import numpy as np
    import h29_process
    model=args.npu_model.resolve(strict=True);inputs=args.npu_inputs.resolve(strict=True)
    if model.suffix.lower()!=".onnx" or inputs.suffix.lower()!=".npz":raise ValueError("Expected local .onnx and .npz")
    with zipfile.ZipFile(inputs) as z:
        if sum(x.file_size for x in z.infolist())>64*1024*1024:raise ValueError("Input fixture too large")
    if model.stat().st_size>model5.h27.cap(args.profile)-1_000_000_000:
        raise MemoryError("Model file exceeds conservative qualification allowance")
    pin=sha(model);inp=sha(inputs);reports={}
    with tempfile.TemporaryDirectory(prefix="MTB-H29-NPU-") as td:
        folder=Path(td)
        for tag,provider in (("cpu","CPUExecutionProvider"),("npu","VitisAIExecutionProvider")):
            wd=folder/tag;wd.mkdir()
            cfg={"provider":provider,"folder":str(wd),"model":str(model),"model_sha256":pin,
                 "inputs":str(inputs),"outputs":str(wd/"out.npz"),"report":str(wd/"receipt.json")}
            cfgpath=wd/"config.json";cfgpath.write_text(json.dumps(cfg),encoding="utf8")
            if model5.psutil.virtual_memory().available<2_000_000_000+model.stat().st_size:
                raise MemoryError("Insufficient system memory for qualification")
            proc,job=h29_process.launch([sys.executable,"-I","-B",str(Path(__file__).resolve()),"--worker",str(cfgpath)],dict(os.environ))
            peak=0;deadline=time.monotonic()+600
            try:
                while proc.poll() is None:
                    peak=max(peak,model5.rss())
                    if peak>model5.h27.cap(args.profile)-120_000_000 or model5.psutil.virtual_memory().available<1_500_000_000:
                        raise MemoryError("Qualification memory guard")
                    if time.monotonic()>deadline:raise TimeoutError("Qualification worker timeout")
                    time.sleep(.05)
                if proc.returncode:raise RuntimeError(provider+" worker failed; check installed AMD ONNX runtime/model compatibility")
                reports[tag]=json.loads((wd/"receipt.json").read_text(encoding="utf8"))
                reports[tag]["sampled_tree_peak_bytes"]=peak
            finally:
                if job is not None:job.drain()
                elif proc.poll() is None:proc.kill()
                proc.wait(timeout=5)
            # Worker exited and job drained; only one model bank at any time.
        with np.load(folder/"cpu/out.npz",allow_pickle=False) as a,np.load(folder/"npu/out.npz",allow_pickle=False) as b:
            if set(a.files)!=set(b.files):raise ValueError("Output inventory mismatch")
            errors=[];parity=True
            for key in a.files:
                x,y=a[key],b[key]
                if x.shape!=y.shape or not np.isfinite(x).all() or not np.isfinite(y).all():
                    raise ValueError("Output shape/non-finite mismatch")
                if x.dtype.kind in "biu" or y.dtype.kind in "biu":
                    parity=parity and np.array_equal(x,y)
                else:
                    parity=parity and bool(np.allclose(x,y,rtol=args.rtol,atol=args.atol))
                errors.append(float(np.max(np.abs(x.astype(np.float64)-y.astype(np.float64)))) if x.size else 0.0)
        if sha(model)!=pin or sha(inputs)!=inp:raise RuntimeError("Owner input changed")
        observed=reports["npu"]["kernel_events"].get("VitisAIExecutionProvider",0)>0
        return {"status":"provider_parity_passed" if parity and observed else "not_qualified",
                "provider_kernel_observed":observed,"cpu_kernel_events":reports["npu"]["kernel_events"].get("CPUExecutionProvider",0),
                "parity":parity,"atol":args.atol,"rtol":args.rtol,"max_absolute_error":max(errors,default=0),
                "model_sha256":pin,"input_sha256":inp,"execution":reports,
                "note":"EP profiling is provider evidence, not independent XDNA hardware telemetry. No production model switching enabled."}

def main():
    p=argparse.ArgumentParser()
    p.add_argument("stage",type=Path);p.add_argument("--cpu-only",action="store_true")
    p.add_argument("--profile",choices=["compact","advanced"],default="compact")
    p.add_argument("--llama-server",type=Path);p.add_argument("--gguf",type=Path)
    p.add_argument("--npu-model",type=Path);p.add_argument("--npu-inputs",type=Path)
    p.add_argument("--atol",type=float,default=1e-3);p.add_argument("--rtol",type=float,default=1e-3)
    args=p.parse_args()
    if bool(args.llama_server)!=bool(args.gguf) or bool(args.npu_model)!=bool(args.npu_inputs):
        p.error("Both model and input paths required for each optional test")
    if not all(math.isfinite(v) and 0<=v<=.1 for v in (args.atol,args.rtol)):p.error("Invalid tolerances")
    if os.name!="nt" and (not args.cpu_only or args.npu_model or args.gguf):p.error("Physical qualification needs Windows; use --cpu-only for preview regression")
    stage=args.stage.resolve(strict=True)
    sys.path.insert(0,str(stage));import model5
    result={"platform":sys.platform,"profile":args.profile,"probe":model5.h27.probe(),
            "preview":preview(stage,args.cpu_only),"llm":{"status":"not_run"},"npu":{"status":"not_run"}}
    if args.gguf:
        try:result["llm"]=llm(model5,args)
        except Exception as exc:result["llm"]={"status":"not_qualified","reason":str(exc)[:180]}
    if args.npu_model and args.gguf and result["llm"]["status"]!="completed":
        result["npu"]={"status":"not_run","reason":"LLM cleanup or qualification not confirmed"}
    elif args.npu_model:
        gc.collect()
        try:result["npu"]=npu(stage,args,model5)
        except Exception as exc:result["npu"]={"status":"not_qualified","reason":str(exc)[:180]}
    print(json.dumps(result,indent=2,allow_nan=False))
    ok=(args.cpu_only or result["preview"]["radeon"]["status"]=="passed")
    if args.gguf:ok=ok and result["llm"]["status"]=="completed" and result["llm"]["text_exact_marker"]
    if args.npu_model:ok=ok and result["npu"]["status"]=="provider_parity_passed"
    return 0 if ok else 1

if __name__=="__main__":
    if len(sys.argv)==3 and sys.argv[1]=="--worker":
        worker(json.loads(Path(sys.argv[2]).read_text(encoding="utf8")))
    else:raise SystemExit(main())
