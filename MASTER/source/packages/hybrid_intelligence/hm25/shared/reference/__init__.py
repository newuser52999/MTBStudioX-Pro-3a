"""Private S2.1 offline precision route. Returns checked decimal strings."""
import json,re
from .hm22 import compute,prepare
from .oracle import check,oracle
def select(op,d):
    if type(d)!=int or not 10<=d<=1000:raise ValueError('Use 10 through 1000 digits')
    return d if not 100<=d<=200 or op in ('norm','sqrt') else 200
def solve(job,d):
    out=compute(job,select(job[0],d))[0]
    if not check(job[0],out,oracle(job),d)[0]:raise ArithmeticError('HM22 independent verification failed')
    return out
def answer(text):
    if len(text)>65536:raise ValueError('Input too long')
    data=json.loads(text)
    if type(data)!=list or len(data)!=4:raise ValueError('Expected [digits,operation,A,B]')
    d,op,a,b=data
    select(op,d)
    for v in a,b:
        if type(v)!=list or len(v)>4096:raise ValueError('Expected bounded arrays')
        for x in v:
            if type(x)==int and x.bit_length()<=8305:continue
            if type(x)!=str or len(x)>2520 or not re.fullmatch(r'[+-]?(?:[0-9]+(?:[.][0-9]*)?|[.][0-9]+)(?:[eE][+-]?[0-9]{1,5})?',x):
                raise ValueError('Use integers or quoted decimal strings')
    out=solve(prepare(op,a,b),d)
    return str(out[0]) if len(out)==1 else json.dumps(list(map(str,out)))
