"""Offline extreme-precision check for HM 2.5 decimal operations.

Target: relative error strictly below 2^-10,000,000 (about 3,010,300 decimal
digits). Each case runs in its own subprocess (never on a frame thread) with a
wall-clock timeout, and reports:
  op, digits, exact_zero, solve_s (HM 2.5 reduction + rounding),
  check_s (HM 2.5's own Fraction oracle), peak_rss_mb,
  independent log2 relative error from GMP/MPFR (gmpy2) at BITS bits,
  meets_requested_digits = error <= 10^-DIGITS; meets_2^-10M = error < 2^-10,000,000
  (exact zero is checked for exact equality, not by relative error).
The HM 2.5 code is imported unchanged; `check` is wrapped only to time it.

usage: python3 -B extreme_check.py [DIGITS] [TIMEOUT_S] [ops...]
"""
import json, os, resource, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
MASTER = os.path.abspath(os.path.join(HERE, '..', '..'))
HM25 = os.path.join(MASTER, 'source/packages/hybrid_intelligence/hm25')
TARGET_BITS = 10_000_000
BITS = TARGET_BITS + 256  # independent reference precision

CASES = {
    'sum_cancel': ('sum', ['1', '1e-1200', '-1'], []),
    'sum_zero': ('sum', ['1', '-1', '0'], []),          # exact zero
    'divide_1_3': ('divide', ['1'], ['3']),
    'divide_22_7': ('divide', ['22'], ['7']),
    'sqrt_2': ('sqrt', ['2'], []),
    'norm3_236': ('norm3', ['2', '3', '6'], []),        # exact 7
    'norm3_irr': ('norm3', ['1', '1', '1'], []),        # sqrt(3)
    'dot_mix': ('dot', ['1.5', '-2.25', '1e-50'], ['3', '4', '7']),
}

def child(name, digits):
    sys.path.insert(0, HM25)
    sys.set_int_max_str_digits(0)
    import decimal as dec
    import shared.hm25 as hm
    timing = {}
    real_check = hm.check
    def timed_check(*a):
        t = time.perf_counter(); r = real_check(*a); timing['check_s'] = time.perf_counter() - t; return r
    hm.check = timed_check
    op, a, b = CASES[name]
    budget = digits + 64
    t = time.perf_counter()
    values, work = hm.solve(op, a, b, digits, budget)
    total = time.perf_counter() - t
    s = str(values[0])
    # Independent reference with GMP/MPFR from the exact inputs.
    import gmpy2
    from gmpy2 import mpfr
    gmpy2.get_context().precision = BITS
    t = time.perf_counter()
    from fractions import Fraction
    Q = lambda x: gmpy2.mpq(Fraction(dec.Decimal(x)))  # exact rational input
    A, B = [Q(x) for x in a], [Q(x) for x in b]
    # Rational-exact where the op allows, one MPFR rounding at BITS otherwise.
    if op == 'sum': ref = mpfr(sum(A, gmpy2.mpq(0)))
    elif op == 'divide': ref = mpfr(A[0] / B[0])
    elif op == 'sqrt': ref = gmpy2.sqrt(mpfr(A[0]))
    elif op == 'norm3': ref = gmpy2.sqrt(mpfr(sum((x * x for x in A), gmpy2.mpq(0))))
    elif op == 'dot': ref = mpfr(sum((x * y for x, y in zip(A, B)), gmpy2.mpq(0)))
    got = mpfr(s)
    ref_s = time.perf_counter() - t
    exact_zero = ref == 0
    # err = m * 2^e with 0.5 <= m < 1, so err < 2^e exactly. log2 at 64 bits
    # only for display: a 10M-bit log2 cost ~27 s per case (slow verification).
    if exact_zero:
        meets_digits = meets_target = got == 0; log2_err = None
    else:
        err = abs(got - ref) / abs(ref)
        if err == 0:
            log2_err = None; meets_digits = meets_target = True
        else:
            e = gmpy2.get_exp(err)
            with gmpy2.local_context(precision=64):
                log2_err = float(gmpy2.log2(mpfr(err, 64)))
                meets_digits = bool(mpfr(err, 64) <= gmpy2.exp10(-digits))
            meets_target = e <= -TARGET_BITS
    peak = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024
    print(json.dumps({'case': name, 'op': op, 'digits': digits, 'exact_zero': exact_zero,
                      'solve_s': round(total - timing.get('check_s', 0), 3), 'check_s': round(timing.get('check_s', 0), 3),
                      'work_digits': work, 'ref_s': round(ref_s, 3), 'peak_rss_mb': round(peak, 1),
                      'log2_rel_err': log2_err, 'result_digits': len(s),
                      'meets_requested_digits': bool(meets_digits), 'meets_2^-10M': bool(meets_target)}))

def main():
    if len(sys.argv) > 1 and sys.argv[1] == '--child':
        return child(sys.argv[2], int(sys.argv[3]))
    digits = int(sys.argv[1]) if len(sys.argv) > 1 else 3_010_310
    timeout = float(sys.argv[2]) if len(sys.argv) > 2 else 900
    names = sys.argv[3:] or list(CASES)
    for n in names:
        t = time.perf_counter()
        try:
            r = subprocess.run([sys.executable, '-B', __file__, '--child', n, str(digits)],
                               capture_output=True, text=True, timeout=timeout)
            line = r.stdout.strip().splitlines()[-1] if r.returncode == 0 and r.stdout.strip() else json.dumps(
                {'case': n, 'digits': digits, 'meets_2^-10M': False, 'error': (r.stderr.strip().splitlines() or ['?'])[-1][:200]})
        except subprocess.TimeoutExpired:
            line = json.dumps({'case': n, 'digits': digits, 'meets_2^-10M': False, 'timeout_s': timeout})
        d = json.loads(line); d['wall_s'] = round(time.perf_counter() - t, 2)
        print(json.dumps(d), flush=True)

if __name__ == '__main__':
    main()
