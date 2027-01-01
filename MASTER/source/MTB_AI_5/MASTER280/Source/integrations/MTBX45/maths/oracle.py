"""Independent 90-digit quadratic reference for linear 3D sphere sweeps."""
from decimal import Decimal as D, getcontext
from random import Random
from math import isfinite, ldexp, frexp
from subprocess import run
import sys
getcontext().prec = 90
rng = Random(70004560)
samples = []
for j in range(12000):
    k = rng.randint(-700, 700)
    p = [rng.randrange(-128, 129) for _ in range(3)]
    v = [-t + rng.randrange(-36, 37) for t in p]
    r = rng.randint(1, 60)
    samples.append([ldexp(x, k) for x in [*p, *v, r]])
payload = ''.join(' '.join(map(repr, row))+'\n' for row in samples)
process = run([sys.argv[1]], text=True, input=payload, capture_output=True, check=True)
answers = process.stdout.splitlines()
if len(answers) != len(samples):
    raise SystemExit("Incomplete TOI output")
hits = mismatches = 0
worst = D(0)
for values, result in zip(samples, answers):
    x,y,z,u,v,w,r = map(D.from_float, values)
    # Remove the common binary scale exactly before evaluating the discriminant.
    unit = D.from_float(ldexp(1., frexp(max(map(abs,values)))[1]-9))
    x,y,z,u,v,w,r = (t/unit for t in (x,y,z,u,v,w,r))
    a = u*u+v*v+w*w
    b = 2*(x*u+y*v+z*w)
    c = x*x+y*y+z*z-r*r
    disc = b*b-4*a*c
    t = None
    if c <= 0:
        t = D(0)
    elif a and b < 0 and disc >= 0:
        t = (-b-disc.sqrt())/(2*a)
        if t > 2:
            t = None
    answer = float(result)
    hits += t is not None
    if not isfinite(answer) or (answer == -1) != (t is None):
        mismatches += 1
    elif t is not None:
        worst = max(worst,abs(t-D.from_float(answer)))
print('3D sweeps',len(samples),'hits',hits,'misses',len(samples)-hits,
      'classification errors',mismatches,'maximum absolute time error',format(worst,'.8E'))
if mismatches or worst > D('1e-13'):
    raise SystemExit(1)
