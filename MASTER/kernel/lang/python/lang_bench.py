"""Python caller for the cross-language suite (ctypes, no extra packages).
call_mod9 / ffi_dd_sum call libmtb_hm.so (the one C++ implementation);
native_dd_sum is an independent pure-Python TwoSum accumulation on 1e6 values
(1e7 would take minutes) and is reported per 1e7 for comparison.
usage: python3 lang_bench.py LIB [all|startup]"""
import ctypes, math, struct, sys, time, array

class Dd(ctypes.Structure):
    _fields_ = [("hi", ctypes.c_double), ("lo", ctypes.c_double)]

def data(n):
    return array.array('d', (math.ldexp(((i * 2654435761) % 9973) - 4986, i % 61 - 30) for i in range(n)))

def native_sum(v):
    s = c = 0.0
    for x in v:
        t = s + x; bp = t - s; e = (s - (t - bp)) + (x - bp)
        s = t; c += e
    hi = s + c
    return hi, c - (hi - s)

def stats(reps, f):
    t = []
    for _ in range(reps):
        a = time.perf_counter_ns(); f(); t.append(time.perf_counter_ns() - a)
    t.sort()
    return t[len(t) // 2], t[min(len(t) - 1, int(len(t) * 0.95))]

def hx(d): return struct.unpack('<Q', struct.pack('<d', d))[0]

def main():
    lib = ctypes.CDLL(sys.argv[1])
    mode = sys.argv[2] if len(sys.argv) > 2 else 'all'
    lib.mtb_hm_cxx_standard.restype = ctypes.c_long
    lib.mtb_hm_run.argtypes = [ctypes.c_uint, ctypes.POINTER(ctypes.c_double), ctypes.c_size_t,
                               ctypes.POINTER(ctypes.c_double), ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
    lib.mtb_hm_run.restype = ctypes.c_int
    lib.mtb_dd_sum.argtypes = [ctypes.POINTER(ctypes.c_double), ctypes.c_size_t]
    lib.mtb_dd_sum.restype = Dd
    std = lib.mtb_hm_cxx_standard()
    def row(test, med, p95, unit, hi, lo):
        print(f"python,-,{std},{test},{med:.4f},{p95:.4f},{unit},{hx(hi):016x},{hx(lo):016x}")
    out = (ctypes.c_double * 4)(); n = ctypes.c_size_t(); x = ctypes.c_double()
    run = lib.mtb_hm_run
    if mode == 'startup':
        x.value = 0.5
        if run(9, ctypes.byref(x), 1, out, 4, ctypes.byref(n)) != 1: sys.exit(3)
        row('startup_call', 0, 0, '-', out[0], out[1]); return
    batch = 10000
    bad = [0]
    def calls():
        for i in range(batch):
            x.value = i * 1e-4
            if run(9, ctypes.byref(x), 1, out, 4, ctypes.byref(n)) != 1: bad[0] += 1
    cm, cp = stats(10, calls)
    if bad[0]: sys.exit(f'mtb_hm_run failed {bad[0]} times')
    row('call_mod9', cm / batch, cp / batch, 'ns/call', out[0], out[1])
    v = data(10_000_000)
    buf = (ctypes.c_double * len(v)).from_buffer(v)  # zero-copy view
    r = [None]
    fm, fp = stats(7, lambda: r.__setitem__(0, lib.mtb_dd_sum(buf, len(v))))
    row('ffi_dd_sum_1e7', fm / 1e6, fp / 1e6, 'ms', r[0].hi, r[0].lo)
    small = v[:1_000_000]
    res = [None]
    nm, np_ = stats(3, lambda: res.__setitem__(0, native_sum(small)))
    row('native_dd_sum_1e6_x10', nm * 10 / 1e6, np_ * 10 / 1e6, 'ms', *res[0])

if __name__ == '__main__':
    main()
