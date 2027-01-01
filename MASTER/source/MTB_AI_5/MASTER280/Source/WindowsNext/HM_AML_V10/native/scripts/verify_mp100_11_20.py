# SPDX-License-Identifier: Apache-2.0
# Adaptation of the supplied seven checks. Decimal arithmetic at 100 digits.
from decimal import Decimal as D, getcontext
import json,math,sys
from pathlib import Path
getcontext().prec=100
def atan_inv(m):
    return sum(D((-1)**i)/(D(m)**(2*i+1)*(2*i+1)) for i in range(82))
pi=16*atan_inv(5)-4*atan_inv(239)
def trig(x,sine=True):
    x -= 2*pi*(x/(2*pi)).to_integral_value()
    term=x if sine else D(1)
    total=term
    for n in range(2+int(sine),150,2):
        term *= -x*x/(n*(n-1))
        total+=term
    return total
def largest():
    A=[[3,1,1],[-1,3,2],[2,-1,4],[1,2,-2]]
    G=[[sum(row[i]*row[j] for row in A) for i in range(3)] for j in range(3)]
    v=[D(1)]*3
    for _ in range(400):
        w=[sum(a*b for a,b in zip(row,v)) for row in G]
        norm=sum(y*y for y in w).sqrt()
        v=[x/norm for x in w]
    if max(abs(x-norm*y) for x,y in zip([sum(a*b for a,b in zip(row,v)) for row in G],v))>D('1e-60'):
        raise ArithmeticError('unconverged reference')
    return norm.sqrt()
z=D('2.048')*trig(pi/64)**2
J=D('1.45')
refs={'M11-HEAT1D-CN-DD':(((1-z)/(1+z))**20,29),
'M12-WASSERSTEIN-1D-DD':(D(3).sqrt()/2,30),
'M12-BURES-W2-DD':(3*D(3).sqrt(),30),
'M13-CONJUGATE-GAUSS-DD':(D(40)/17,30),
'M14-JACOBI-SVD-DD':(largest(),29),
'M15-FFT-PARSEVAL-DD':(sum((trig(D('.7')*i)+D('.3')*trig(D('1.1')*i,False))**2 for i in range(16)),29),
'M19-NEOHOOKEAN-AD-DD':(D('2.75')+(D(7)/3*J.ln()-D('2.5'))*D('1.3')/J,29)}
def verify(rows):
    table={r['id']:r for r in rows}
    if len(table)!=28 or len(rows)!=28 or not refs.keys()<=table.keys(): raise ValueError('missing or duplicate cases')
    for key,(expected,digits) in refs.items():
        p=table[key].get('ddPair')
        if not isinstance(p,list) or len(p)!=2 or not all(type(x) in (int,float) and math.isfinite(x) for x in p):raise ValueError(key)
        delta=abs(sum(D.from_float(float(x)) for x in p)-expected)
        print(key,format(delta,'.3e'),10**-digits)
        if delta>D(10)**-digits: raise ArithmeticError(key)
if __name__=='__main__': verify(json.loads(Path(sys.argv[1]).read_text())['results'])
