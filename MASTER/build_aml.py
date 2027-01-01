"""Build the local maths worker from this tree only. Preserve an existing binary."""
from pathlib import Path
import os,sys,subprocess,shutil,tempfile
import verify
root=Path(__file__).resolve().parent
worker='mtb_h26_ai_worker'+('.exe' if os.name=='nt' else '')
out=root/'bin'/worker
if out.exists():
    print('Checking existing worker. Use a fresh directory to rebuild.')
    verify.verify(out)
else:
    with tempfile.TemporaryDirectory(prefix='hm-aml-') as tmp:
        subprocess.run(['cmake','-S',root/'source','-B',tmp,'-DCMAKE_BUILD_TYPE=Release','-DFETCHCONTENT_FULLY_DISCONNECTED=ON'],check=True)
        subprocess.run(['cmake','--build',tmp,'--config','Release','--parallel','2','--target','mtb_h26_ai_worker'],check=True)
        exe=next(Path(tmp).rglob(worker))
        verify.verify(exe)
        out.parent.mkdir(exist_ok=True)
        with exe.open('rb') as src,out.open('xb') as dst:shutil.copyfileobj(src,dst)
        shutil.copymode(exe,out)
print('Ready',out)
