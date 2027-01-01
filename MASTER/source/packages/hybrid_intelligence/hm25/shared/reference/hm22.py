"""MTB HM 2.2 offline reference candidate. Decimal inputs, Hamilton wxyz."""
from decimal import Decimal as D, Context, localcontext, Inexact, ROUND_HALF_EVEN
TIERS=range(1000,9,-1)
OPS=('sum','dot','norm','norm3','matrix4','quaternion','divide','sqrt')
def vector(xs):
    if len(xs)>4096:raise ValueError('too many elements')
    out=[]
    for x in xs:
        if type(x) not in (int,str,D):raise TypeError('use exact decimal strings, Decimal or integers')
        v=D(x)
        if not v.is_finite() or len(v.as_tuple().digits)>2500 or abs(v.adjusted())>3000:raise ValueError('outside reference range')
        out.append(v)
    return tuple(out)
def prepare(op,a,b=()):
    a,b=vector(a),vector(b)
    if op not in OPS or not a:raise ValueError('operation or empty input')
    if op in ('sum','norm','norm3','sqrt'):
        if b:raise ValueError('unexpected second operand')
    elif len(a)!=len(b):raise ValueError('dimensions')
    if len(a)!={'matrix4':16,'norm3':3,'quaternion':4,'divide':1,'sqrt':1}.get(op,len(a)):raise ValueError('shape')
    if op=='sqrt' and a[0]<0:raise ValueError('negative radicand')
    if op=='divide' and not b[0]:raise ZeroDivisionError()
    return op,a,b
def _exact(op,a,b):
    def dot(x,y):return sum((u*v for u,v in zip(x,y)),D(0))
    if op=='sum':return (sum(a,D(0)),)
    if op=='dot':return (dot(a,b),)
    if op in ('norm','norm3'):return (dot(a,a),)
    if op=='matrix4':return tuple(dot(a[i:i+4],b[j::4]) for i in range(0,16,4) for j in range(4))
    if op=='quaternion':
        w,x,y,z=a;l,m,o,p=b
        return (w*l-x*m-y*o-z*p,w*m+x*l+y*p-z*o,w*o-x*p+y*l+z*m,w*p+x*o-y*m+z*l)
    return a
def compute(job,digits):
    """Prepared trusted job. Return decimal tuple and peak working precision."""
    if digits not in TIERS:raise ValueError('tier')
    op,a,b=job
    work=digits+12
    while True:
        with localcontext(Context(prec=work,rounding=ROUND_HALF_EVEN)) as c:
            c.traps[Inexact]=True
            try:vals=_exact(op,a,b)
            except Inexact:
                if work>=32768:raise ArithmeticError('working precision exhausted')
                work=min(32768,work*2)
                continue
            c.traps[Inexact]=False
            c.prec=digits+2
            if op in ('sqrt','norm','norm3'):return (vals[0].sqrt(),),work
            if op=='divide':return (a[0]/b[0],),work
            return tuple(+x for x in vals),work
def evaluate(op,a,b=(),digits=1000):
    return compute(prepare(op,a,b),digits)[0]
