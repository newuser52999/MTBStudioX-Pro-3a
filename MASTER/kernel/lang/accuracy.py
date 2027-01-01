"""Exact reference for the 1e7 (and 1e6) sums using gmpy2/MPFR at 4096 bits
(every input is an exact dyadic, so the sum is exact), and the exact module 9
value for the last call_mod9 input. Prints relative error of hi+lo per row."""
import csv, math, struct, sys
import gmpy2
from gmpy2 import mpfr

gmpy2.get_context().precision = 4096

def val(h): return struct.unpack('<d', struct.pack('<Q', int(h, 16)))[0]

def exact_sum(n):
    s = mpfr(0)
    for i in range(n):
        s += mpfr(math.ldexp(((i * 2654435761) % 9973) - 4986, i % 61 - 30))
    return s

ref = {'1e7': exact_sum(10_000_000)}
ref['1e6'] = exact_sum(1_000_000)
x = mpfr(9999 * 1e-4)  # the exact double every caller passes last
mod9 = (gmpy2.sin(x), gmpy2.cos(x))
print('lang,caller_std,lib_std,test,rel_err_hi_plus_lo,bits_equal_to_cpp20_lib20')
rows = list(csv.DictReader(open(sys.argv[1])))
# Correction check: a timed row with a non-positive median is a broken benchmark
# (Rust once hoisted repeated runs and reported 0 ms).
bad = [r for r in rows if r['unit'] != '-' and float(r['median']) <= 0]
for r in bad: print(f"INVALID TIMING {r['lang']} {r['lib_std']} {r['test']} median={r['median']}", file=sys.stderr)
base = {r['test']: (r['hi_hex'], r['lo_hex']) for r in rows if r['lang'] == 'cpp' and r['caller_std'] == '202002' and r['lib_std'] == '202002'}
for r in rows:
    hi, lo = mpfr(val(r['hi_hex'])), mpfr(val(r['lo_hex']))
    t = r['test']
    if t == 'call_mod9':
        err = max(abs(hi - mod9[0]) / abs(mod9[0]), abs(lo - mod9[1]) / abs(mod9[1]))  # values = (sin, cos)
    else:
        e = ref['1e6'] if '1e6' in t else ref['1e7']
        err = abs((hi + lo) - e) / abs(e)
    same = base.get(t) == (r['hi_hex'], r['lo_hex'])
    print(f"{r['lang']},{r['caller_std']},{r['lib_std']},{t},{float(err):.3e},{same}")
if bad: sys.exit(1)
