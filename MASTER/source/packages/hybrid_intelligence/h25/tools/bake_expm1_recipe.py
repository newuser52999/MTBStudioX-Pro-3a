"""Bake one compact illustrative Chebyshev recipe from the H2.4 C ABI.
Not a replacement for H2.4; sampled verification only, no formal bound.
Usage: python bake_expm1_recipe.py path/to/libmath.so
"""
import ctypes as c, math, sys
from pathlib import Path
import mpmath as mp
mp.mp.dps=90
class Dd(c.Structure):_fields_=[('hi',c.c_double),('lo',c.c_double)]
l=c.CDLL(str(Path(sys.argv[1]).resolve()))
l.mtb_dd_expm1.argtypes=[Dd];l.mtb_dd_expm1.restype=Dd
l.mtb_dd_div.argtypes=[Dd,Dd];l.mtb_dd_div.restype=Dd
n=32
theta=[mp.pi*(k+mp.mpf('.5'))/n for k in range(n)]
vals=[]
for th in theta:
    x=float(mp.cos(th)/8)
    y=l.mtb_dd_div(l.mtb_dd_expm1(Dd(x,0)),Dd(x,0))
    vals.append(mp.mpf(y.hi)+mp.mpf(y.lo))
coef=[]
for j in range(11):
    factor=mp.mpf(1 if j==0 else 2)/n
    coef.append(float(factor*mp.fsum(v*mp.cos(j*t) for v,t in zip(vals,theta))))
for c0 in coef:print(c0.hex()+',')
