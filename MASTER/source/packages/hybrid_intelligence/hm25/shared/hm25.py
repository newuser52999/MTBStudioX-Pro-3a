"""HM 2.5 experimental offline service. Uses the packaged decimal reference."""
import decimal as dec
import json
import re
from .reference.hm22 import _exact, OPS
from .reference.oracle import check, oracle

class BudgetExceeded(ArithmeticError):
    pass

def solve(op,left,right,digits,budget):
    """Return decimal tuple and working precision. Budget is caller-owned."""
    if type(digits)!=int or type(budget)!=int or min(digits,budget)<1:
        raise ValueError('positive precision and budget required')
    if digits+2>budget or budget>min(dec.MAX_PREC,dec.MAX_EMAX)//8:
        raise BudgetExceeded('precision or index space')
    if op not in OPS or not left or len(left)!={'norm3':3,'matrix4':16,'quaternion':4,
                                                'sqrt':1,'divide':1}.get(op,len(left)):
        raise ValueError('operation or dimensions')
    if len(right)!=(0 if op in ('sum','norm','norm3','sqrt') else len(left)):
        raise ValueError('dimensions')
    chars=0
    def parse(s):
        nonlocal chars
        if type(s)==int: s=str(s)
        if not isinstance(s,str): raise ValueError('decimal strings required')
        chars+=len(s)
        if chars>budget: raise BudgetExceeded('input characters')
        if not re.fullmatch(r'[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?',s):
            raise ValueError('finite decimal required')
        v=dec.Decimal(s)
        if not v.is_finite() or max(abs(v.adjusted()),abs(v.as_tuple().exponent))>budget:
            raise BudgetExceeded('decimal span')
        return v if v else dec.Decimal(0)
    a,b=(tuple(map(parse,v)) for v in (left,right))
    if (op=='sqrt' and a[0]<0) or (op=='divide' and not b[0]):
        raise ValueError('domain')
    job=op,a,b
    # Exact reductions, then a single rounding. Never silently drop a term.
    work=digits+2
    limit=4*budget+len(str(len(a)))+4
    while True:
        with dec.localcontext(dec.Context(prec=work,Emin=-limit,Emax=limit,
                                         rounding=dec.ROUND_HALF_EVEN)) as ctx:
            ctx.traps[dec.Inexact]=True
            try:
                vals=_exact(*job)
            except dec.Inexact:
                if work==limit: raise BudgetExceeded('work precision')
                work=min(limit,work*2)
                continue
            ctx.traps[dec.Inexact]=False
            ctx.prec=digits+2
            if op in ('norm','norm3','sqrt'): result=(vals[0].sqrt(),)
            elif op=='divide': result=(a[0]/b[0],)
            else: result=tuple(+x for x in vals)
            break
    if not check(op,result,oracle(job),digits)[0]:
        raise ArithmeticError('independent rational check failed')
    return result,work

def answer(text,budget):
    digits,op,a,b=json.loads(text)
    if type(a)!=list or type(b)!=list: raise ValueError('arrays required')
    values,_=solve(op,a,b,digits,budget)
    return str(values[0]) if len(values)==1 else json.dumps(list(map(str,values)))
