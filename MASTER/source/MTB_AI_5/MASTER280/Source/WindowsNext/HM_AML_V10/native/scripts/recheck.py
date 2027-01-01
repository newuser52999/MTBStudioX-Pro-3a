"""Run from the source root after building. Pass directory of compiled binaries."""
import json,sys,subprocess,os,pathlib,hashlib
from pathlib import Path
out=Path('verification.json')
out.unlink(missing_ok=True)
summary={}
for suffix,n,script,checks in [('',21,'verify_multiprecision.py',6),('_06_10',19,'verify_mp100_06_10.py',11),('_11_20',28,'verify_mp100_11_20.py',7)]:
    exe=Path(sys.argv[1]).resolve()/('mtb_math_tests'+suffix+('.exe' if os.name=='nt' else ''))
    data=subprocess.check_output([str(exe)])
    doc=json.loads(data)
    rows=doc['results']
    if len(rows)!=n or len({r['id'] for r in rows})!=n or any(r['passed'] is not True for r in rows) or doc['passedTests']!=n or doc['totalTests']!=n:
        raise ValueError('incomplete native suite')
    dest=Path('results'+suffix+'.json')
    dest.write_bytes(data)
    log=subprocess.check_output([sys.executable,'scripts/'+script,str(dest)],text=True)
    lines=[line.strip() for line in log.splitlines() if line.strip().startswith('M')]
    if len(lines)!=checks: raise ValueError('incomplete decimal suite')
    Path('decimal'+suffix.replace('_','-')+'.txt' if suffix else 'decimal-check.txt').write_text(log)
    summary[dest.name]=dict(sha256=hashlib.sha256(data).hexdigest(),native=len(rows),decimal=lines)
out.write_text(json.dumps(summary,indent=2))
print('Validated',sum(x['native'] for x in summary.values()),'native rows and',sum(len(x['decimal']) for x in summary.values()),'decimal checks')
