# SPDX-License-Identifier: Apache-2.0
# Adapted from supplied verification formulas. Missing cases are errors.
import json, decimal, sys, math
from pathlib import Path
decimal.getcontext().prec=100
D=decimal.Decimal
def trig(x,sine=False):
    term=x if sine else D(1)
    v=term
    for j in range(2+int(sine),130,2):
        term*=-x*x/(j*(j-1))
        v+=term
    return v
def atan_inv(m):
    return sum((-D(1))**j/(D(m)**(2*j+1)*(2*j+1)) for j in range(80))
pi=16*atan_inv(5)-4*atan_inv(239)
x,y=D('.4'),D('-.7')
a=(x*y).exp()
c,s=trig(x+2*y),trig(x+2*y,True)
t2=D('1.95')
refs={
'M06-TR-ROSENBROCK-DD':D(1),'M06-ALM-CIRCLE-DD':D(1),
'M07-SO3-EXPLOG-DD':1-(1-trig(t2.sqrt()))*D('1.46')/t2,
'M07-QUAT-SLERP-DD':D(3).sqrt()/2,
'M08-GEODESIC-S2-DD':pi/2,
'M09-DUAL-FWD-DD':y*a+c,
'M09-HYPERDUAL-DD':(1+x*y)*a-2*s,
'M09-REVERSE-TAPE-DD':x*a+2*c,
'M09-HVP-DD':(y*y*a-s)*D('.3')+((1+x*y)*a-2*s)*D('-1.1'),
'M10-YOSHIDA8-KEPLER-DD':D('-.5'),'M10-YOSHIDA8-HARMONIC-DD':D(1)}
def verify(data):
    rows=data['results']
    byid={r['id']:r for r in rows}
    if len(byid)!=len(rows) or len(rows)!=19 or not refs.keys()<=byid.keys():
        raise ValueError('Missing or duplicate results')
    for tid,ref in refs.items():
        pair=byid[tid]['ddPair']
        if not isinstance(pair,list) or len(pair)!=2 or not all(type(x) in (int,float) and math.isfinite(x) for x in pair):
            raise ValueError(tid)
        value=sum(D.from_float(float(x)) for x in pair)
        err=abs(value-ref)/max(abs(ref),D(1))
        tol=D('1e-15' if 'KEPLER' in tid else '1e-21' if 'HARMONIC' in tid else '1e-28')
        print(tid,format(err,'.3e'),tol)
        if err>tol: raise ValueError(tid)
if __name__=='__main__':
    verify(json.loads(Path(sys.argv[1] if len(sys.argv)>1 else 'results_06_10.json').read_text()))
