from pathlib import Path
import os,sys,random,time,statistics,tempfile,platform,tracemalloc,traceback
from fractions import Fraction as F
from decimal import Decimal as D,localcontext
from .hm22 import *
def oracle(job):
    op,a,b=job
    a,b=list(map(F,a)),list(map(F,b))
    if op=='sum':return (sum(a),)
    if op=='divide':return (a[0]/b[0],)
    if op=='sqrt':return (a[0],)
    if op in ('norm','norm3'):return (sum(x**2 for x in a),)
    if op=='dot':return (sum(a[i]*b[i] for i in range(len(a))),)
    if op=='matrix4':
        out=[F(0)]*16
        for k in range(4):
            for i in range(4):
                for j in range(4):out[4*i+j]+=a[4*i+k]*b[4*k+j]
        return tuple(out)
    if op!='quaternion':raise ValueError(op)
    # Independent signed Hamilton basis product table. 1 denotes the scalar.
    tab=((1,2,3,4),(2,-1,4,-3),(3,-4,-1,2),(4,3,-2,-1))
    out=[F(0)]*4
    for i in range(4):
        for j in range(4):
            k=tab[i][j];out[abs(k)-1]+=(1 if k>0 else -1)*a[i]*b[j]
    return tuple(out)
def check(op,answers,truth,d):
    if len(answers)!=len(truth):raise ValueError('incomplete output')
    errors=[];scale=10**d;ok=True
    for val,t in zip(answers,truth):
        x=F(val)
        if not t:
            ok=ok and x==0
            continue
        if op in ('norm','norm3','sqrt'):
            # Square exact positive bounds. Squared residual bounds relative root error.
            y=x*x
            ok=ok and x>=0 and t*(scale-1)**2<=y*scale**2<=t*(scale+1)**2
            errors.append(abs(y-t)/t)
        else:
            delta=abs(x-t)
            ok=ok and delta*scale<=abs(t)
            errors.append(delta/abs(t))
    return ok,max(errors,default=F(0))
def fixtures():
    rng=random.Random(2201000)
    def num(n):return ('-' if rng.randrange(2) else '')+str(rng.randrange(1,10))+'.'+''.join(str(rng.randrange(10)) for _ in range(n))+'e'+str(rng.randint(-12,12))
    for op in OPS:
        for i in range(36):
            n={'norm3':3,'matrix4':16,'quaternion':4,'divide':1,'sqrt':1}.get(op,12)
            width=(18,75,145,530,1050,30)[i%6]
            a=[num(width) for _ in range(n)]
            b=[num(width) for _ in range(n)] if op in ('dot','matrix4','quaternion','divide') else []
            if op=='sqrt':a[0]=a[0].lstrip('-')
            if i==0:a=[0]*n
            if i in (1,2,3):
                if op in ('sum','dot'):
                    a=['1e1200',('1e-1200' if i==1 else 0),'-1e1200']
                    if i==3:a=[12345,17]
                    if b:b=[6789,19] if i==3 else [1,1,1]
                if op in ('norm','norm3','sqrt'):a=[['2','1e-2400','1e2400'][i-1]]*n
                if op=='divide':a=[1];b=[3,7,97][i-1:i]
                if op=='matrix4':a=['1e1200',1,'-1e1200',0]*4;b=[1]*16
                if op=='quaternion':a=[1,2,3,4];b=[5,6,7,8]
            if op=='dot' and i in (4,5):a,b=([12345],[6789]) if i==4 else ([17],[19])
            if op=='norm3' and i==4:a=[2,3,6]
            if op=='matrix4' and i==5:a=b=list(range(16))
            yield prepare(op,a,b)
