"""Test the optional HM 2.5 offline host. Supplied decimal strings are retained."""
import json,sys
from decimal import Decimal as D
from pathlib import Path
sys.path.insert(0,sys.argv[1])
from hm25_test import calculate
from shared.hm25 import BudgetExceeded
def calc(d,op,a,b):
 return D(calculate(json.dumps([d,op,a,b]),65536))
levels=[100,200,300,400,500,700,1000,1200,10000,12000,12347]
for d in levels:
 x='1e-'+str(d)
 assert calc(d,'sum',['1',x,'-1'],[])==D(x)
 assert calc(d,'dot',['1e-'+str(d//2)],['1e-'+str(d-d//2)])==D(x)
 assert calc(d,'norm3',['3e-'+str(d),'4e-'+str(d),'0'],[])==D('5e-'+str(d))
 assert calc(d,'sqrt',['1e-'+str(2*d)],[])==D(x)
 assert calc(d,'divide',['6e-'+str(d)],['2e-'+str(d)])==3
 print(d,'digits passed')
try:calculate('[1200,"sqrt",["2"],[]]',400)
except BudgetExceeded:pass
else:raise AssertionError('budget ignored')
print(5*len(levels),'arithmetic checks and budget rejection passed')
