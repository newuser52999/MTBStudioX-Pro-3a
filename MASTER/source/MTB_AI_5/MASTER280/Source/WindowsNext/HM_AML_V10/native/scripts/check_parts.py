import sys,subprocess,decimal
decimal.getcontext().prec=100
D=decimal.Decimal
rows=subprocess.check_output([sys.argv[1]],text=True).splitlines()
if len(rows)!=8: raise ValueError("expected eight samples")
for row in rows:
    x,h,l=[D.from_float(float.fromhex(i)) for i in row.split()]
    name="sqrt" if x==2 else "ln" if 0<x<1 else "exp"
    ref=getattr(x,name)()
    print(name,format(x,'.5g'),"relative error",format(abs((h+l-ref)/ref),'.4e'))
