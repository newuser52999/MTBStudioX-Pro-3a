"""Study 112 lesson parser and stable keys adapted from Study100."""
import hashlib

import pathlib
import re

P = pathlib.Path(__file__).resolve().parent
IDS = [f"{i:02d}" for i in range(1,113)]
ENGINES = ("Character","Shape","Text-to-3D","Stage","Asset","Video","Movie","Music")
ROUTES = {
    "101":(0,), "102":(0,6), "103":(0,4), "104":(1,2), "105":(1,4),
    "106":(3,), "108":(5,6), "109":(5,6),
    "01": (1,2,4), "02": (5,6), "03": (7,6,3), "04": (4,),
    "05": (0,6), "07": (3,6), "08": (6,4), "09": (5,3),
    "10": (0,3), "11": (0,3), "12": (0,6), "13": (3,4), "14": (3,1,5)
}

def engines(i):
    return [ENGINES[j] for j in ROUTES.get(i,range(8))]

def load(study_file=None):
    target = pathlib.Path(study_file) if study_file else P / "MTB_AI_Study.txt"
    if study_file is None and P.is_file():
        import zipfile
        with zipfile.ZipFile(P) as z:
            data=z.read("MTB_AI_Study.txt").decode("utf-8-sig")
    else:
        data = target.read_text(encoding="utf-8-sig")
    body, _, project = data.partition("\nFinal project")
    if re.search(r"(?m)^\[",project):
        raise ValueError("Lesson after final project")
    cards = {}
    parts = re.split(r"(?m)^\[",body)
    for part in parts[1:]:
        m = re.match(r"([0-9]{2}|1[01][0-9])\] (.+)",part,re.S)
        if not m:
            raise ValueError("Invalid lesson header")
        i, text = m.groups()
        lines = text.rstrip("\n").splitlines()
        if i in cards or len(lines)!=6 or not lines[0].strip():
            raise ValueError(f"Invalid or duplicate lesson {i}")
        for name, line in zip(("Source","Learn","Question","Check","Try"),lines[1:]):
            if not line.startswith(name+" ") or not line[len(name):].strip():
                raise ValueError(f"Missing {name} in lesson {i}")
        cards[i] = lines
    if list(cards)!=IDS[:len(cards)] or len(cards) not in (14,29,35,60,100,112) or ("Advanced algorithms 01-112" in parts[0] and len(cards)!=112) or ("MCP study 01-100" in parts[0] and len(cards)!=100) or ("SOV CodeV 01-60" in parts[0] and len(cards)!=60) or ("Theta study 01-35" in parts[0] and len(cards)!=35):
        raise ValueError("Expected ordered lessons 01-14, 01-29, 01-35 or 01-60 or 01-100 or 01-112")
    return cards

def record(i,lines):
    text=f"[{i}] "+"\n".join(lines)
    return hashlib.sha256(text.encode()).hexdigest(),text

