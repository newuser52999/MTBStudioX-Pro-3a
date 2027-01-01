"""Read-only offline input verification. Never extracts or changes originals."""
import argparse, hashlib, json, zipfile
from pathlib import Path

def filehash(path):
    h=hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda:f.read(1024*1024),b""):h.update(block)
    return h.hexdigest()

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--h27",type=Path,required=True)
    parser.add_argument("--v280",type=Path,required=True)
    args=parser.parse_args()
    lock=json.loads(Path(__file__).with_name("dependency_lock.json").read_text())
    for name,path in (("h27",args.h27),("v280",args.v280)):
        if filehash(path)!=lock["inputs"][name]["sha256"]:
            raise SystemExit("Input digest mismatch: "+name)
    with zipfile.ZipFile(args.v280) as z:
        for item in lock["v280_owner_weight_and_learning_entries"]+lock["v280_original_notice_refs"]:
            if hashlib.sha256(z.read(item["path"])).hexdigest()!=item["sha256"]:
                raise SystemExit("Entry digest mismatch: "+item["path"])
    print(json.dumps({"archive_inputs_verified":2,
        "owner_weight_and_learning_entries_verified":len(lock["v280_owner_weight_and_learning_entries"]),
        "original_notice_entries_verified":len(lock["v280_original_notice_refs"]),
        "network_used":False,"inputs_modified":False}))
if __name__=="__main__":main()
