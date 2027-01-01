"""Check H2.7 test_engines.py JSONL for actual H3.x routing (default H3.0)."""
import json,re,sys
from pathlib import Path
version=sys.argv[2] if len(sys.argv)>2 else "H3.0"
assert version in ("H3.0","H3.1")
rows=[json.loads(s) for s in Path(sys.argv[1]).read_text(encoding="utf-8-sig").splitlines()]
assert len(rows)==49 and rows[-1]["total"]==rows[-1]["passed"]==48
assert rows[-1]["fallback"]==0 and rows[-1]["weights_sha256_before_after_equal"]
expected={(r,m,p) for r in ("character","shape","text3d","stage","asset","video","movie","music") for m in ("native","ai","hybrid") for p in ("compact","advanced")}
actual=set()
guarded=exact=0
for row in rows[:-1]:
    key=(row["route"],row["mode"],row["profile"])
    assert key not in actual and row["ok"] and not row["fallback"]
    actual.add(key)
    match=re.search(r" math="+re.escape(version)+r" guarded=(\d+) exact=(\d+) rejected=(\d+)$",row["receipt"])
    assert match
    g,e,r=map(int,match.groups())
    assert g+e>0 and r==0
    guarded+=g;exact+=e
assert actual==expected
print(json.dumps(dict(cases=len(actual),guarded=guarded,exact=exact,rejected=0,all_routes_present=True)))
