"""Compare original owner-generated V280 artifacts against H3.0 by route.
No external assets, no checkpoint writes. All outputs in a disposable folder.
Timings are single local end-to-end observations, not physical Windows benchmarks.
"""
import csv,io,json,math,subprocess,sys,tempfile,time,wave
from pathlib import Path
import array
ROUTES=("character","shape","text3d","stage","asset","video","movie","music")

def run(worker,folder,route,mode,weights):
    args=[str(worker),str(folder),mode,route]
    if mode!="native":args+=["--weights",str(weights)]
    t=time.perf_counter()
    p=subprocess.run(args,stdin=subprocess.DEVNULL,capture_output=True,text=True,timeout=900)
    if p.returncode or "Reopened " not in p.stdout:raise RuntimeError(route+" "+p.stderr[:300])
    return round(time.perf_counter()-t,4)

def inventory(root):
    return {(p.relative_to(root)).as_posix():p for p in (root/"Generated").rglob("*") if p.is_file()}

def obj_compare(a,b):
    left=a.read_text().splitlines();right=b.read_text().splitlines()
    assert len(left)==len(right)
    max_delta=0.;normal_count=0
    for x,y in zip(left,right):
        if x.startswith("vn ") and y.startswith("vn "):
            u=list(map(float,x.split()[1:]));v=list(map(float,y.split()[1:]));assert len(u)==len(v)==3
            assert all(math.isfinite(n) for n in u+v)
            max_delta=max(max_delta,max(abs(i-j) for i,j in zip(u,v)));normal_count+=1
        else:assert x==y,("topology/position/UV changed",a.name,x[:120],y[:120])
    assert max_delta<=2e-6,(a.name,max_delta)
    return {"normal_count":normal_count,"max_abs_normal_delta":max_delta}

def skin_compare(a,b):
    x=list(csv.reader(io.StringIO(a.read_text())));y=list(csv.reader(io.StringIO(b.read_text())))
    assert x[0]==y[0] and len(x)==len(y)
    max_delta=0.;before=0.;after=0.
    for l,r in zip(x[1:],y[1:]):
        assert len(l)==len(r)==9
        assert [l[i] for i in (0,1,3,5,7)]==[r[i] for i in (0,1,3,5,7)]
        u=[float(l[i]) for i in (2,4,6,8)];v=[float(r[i]) for i in (2,4,6,8)]
        assert all(math.isfinite(n) and 0<=n<=1 for n in u+v)
        max_delta=max(max_delta,max(abs(i-j) for i,j in zip(u,v)))
        before=max(before,abs(math.fsum(u)-1));after=max(after,abs(math.fsum(v)-1))
    assert max_delta<=1e-6 and after<=2e-7 and after<=before,(max_delta,after)
    return {"max_abs_weight_delta":max_delta,"old_max_sum_residual":before,"new_max_sum_residual":after}

def pcm_compare(a,b):
    with wave.open(str(a),"rb") as u,wave.open(str(b),"rb") as v:
        assert u.getparams()==v.getparams() and u.getsampwidth()==2
        x=array.array("h",u.readframes(u.getnframes()));y=array.array("h",v.readframes(v.getnframes()))
    if sys.byteorder!="little":x.byteswap();y.byteswap()
    assert len(x)==len(y)
    difference=max((abs(i-j) for i,j in zip(x,y)),default=0)
    assert difference<=1,(a.name,difference)
    return {"pcm_samples":len(x),"max_pcm_delta":difference}

def compare(old,new):
    a=inventory(old);b=inventory(new);assert a.keys()==b.keys(),("inventory mismatch",set(a)^set(b))
    unchanged=0;changed=[]
    for key in a:
        x,y=a[key],b[key]
        if x.suffix==".wav":
            detail=pcm_compare(x,y)
        elif x.name=="skin-weights.csv":
            detail=skin_compare(x,y)
        elif x.suffix==".obj":
            detail=obj_compare(x,y)
        elif x.suffix in (".avi",".ppm",".pgm"):
            u,v=x.read_bytes(),y.read_bytes();assert len(u)==len(v)
            delta=max((abs(i-j) for i,j in zip(u,v)),default=0)
            assert delta<=1,(x.name,"pixel/container byte delta",delta)
            detail={"max_byte_delta":delta}
        else:
            assert x.read_bytes()==y.read_bytes(),("unexpected changed output",x.name)
            detail={}
        if x.read_bytes()==y.read_bytes():unchanged+=1
        else:changed.append(dict(file=x.name,**detail))
    return {"files":len(a),"byte_identical":unchanged,"changed_within_bounds":changed}

def main():
    old,new,weights=map(lambda x:Path(x).resolve(strict=True),sys.argv[1:4])
    modes=sys.argv[4:] or ["native"]
    for mode in modes:
        for route in ROUTES:
            with tempfile.TemporaryDirectory(prefix="MTB-H30-parity-") as td:
                a,b=Path(td)/"old",Path(td)/"new"
                t1=run(old,a,route,mode,weights);t2=run(new,b,route,mode,weights)
                print(json.dumps(dict(route=route,mode=mode,old_seconds=t1,new_seconds=t2,**compare(a,b))),flush=True)
if __name__=="__main__":main()
