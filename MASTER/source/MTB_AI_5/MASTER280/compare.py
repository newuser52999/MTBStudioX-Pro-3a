"""Read-only path comparison. Never apply a projection over a full checkout."""
import sys,hashlib,json
from pathlib import Path
if len(sys.argv)!=2:
    raise SystemExit("Usage: python compare.py path-to-checkout")
base=Path(__file__).resolve().parent
root=Path(sys.argv[1]).resolve(strict=True)
if not (root/'WindowsNext'/'Source'/'Core'/'hybrid_engine.hpp').is_file():
    raise SystemExit("Select the directory containing WindowsNext")
def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
counts={}
for name,expected in json.loads((base/'Evidence'/'changes.json').read_text(encoding='utf8')).items():
    f=root/name
    if f.is_symlink() or not f.resolve().is_relative_to(root) or (f.exists() and not f.is_file()):
        state='CONFLICT'
    else:
        current=sha(f) if f.is_file() else None
        state='PRESENT' if current==expected['candidate'] else ('MATCH' if current else 'NEW') if current==expected['base'] else 'CONFLICT'
    counts[state]=counts.get(state,0)+1
    if state=='CONFLICT':print(state,name)
print(counts)
sys.exit(int('CONFLICT' in counts))
