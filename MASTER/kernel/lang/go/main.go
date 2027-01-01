// Go caller for the cross-language suite. cgo links libmtb_hm.so (the one C++
// implementation) for call_mod9 and ffi_dd_sum; native_dd_sum is an
// independent Go TwoSum accumulation. Same data and CSV as the C++ caller.
package main

/*
#cgo LDFLAGS: -lmtb_hm
#include <stddef.h>
typedef struct { double hi, lo; } mtb_dd;
long mtb_hm_cxx_standard(void);
int mtb_hm_run(unsigned id, const double* args, size_t n, double* out, size_t cap, size_t* n_out);
mtb_dd mtb_dd_sum(const double* v, size_t n);
*/
import "C"

import (
	"fmt"
	"math"
	"os"
	"sort"
	"time"
	"unsafe"
)

func data(n int) []float64 {
	v := make([]float64, n)
	for i := 0; i < n; i++ {
		m := int64((uint64(i)*2654435761)%9973) - 4986
		v[i] = math.Ldexp(float64(m), i%61-30)
	}
	return v
}

func nativeSum(v []float64) (float64, float64) {
	s, c := 0.0, 0.0
	for _, x := range v {
		t := s + x
		bp := t - s
		e := (s - (t - bp)) + (x - bp)
		s = t
		c += e
	}
	hi := s + c
	return hi, c - (hi - s)
}

func stats(reps int, f func()) (float64, float64) {
	t := make([]float64, reps)
	for r := range t {
		a := time.Now()
		f()
		t[r] = float64(time.Since(a).Nanoseconds())
	}
	sort.Float64s(t)
	p := int(float64(reps) * 0.95)
	if p > reps-1 {
		p = reps - 1
	}
	return t[reps/2], t[p]
}

func main() {
	mode := "all"
	if len(os.Args) > 1 {
		mode = os.Args[1]
	}
	lib := int64(C.mtb_hm_cxx_standard())
	row := func(test string, med, p95 float64, unit string, hi, lo float64) {
		fmt.Printf("go,-,%d,%s,%.4f,%.4f,%s,%016x,%016x\n", lib, test, med, p95, unit, math.Float64bits(hi), math.Float64bits(lo))
	}
	out := make([]float64, 4)
	var n C.size_t
	if mode == "startup" {
		x := 0.5
		if C.mtb_hm_run(9, (*C.double)(unsafe.Pointer(&x)), 1, (*C.double)(unsafe.Pointer(&out[0])), 4, &n) != 1 {
			os.Exit(3)
		}
		row("startup_call", 0, 0, "-", out[0], out[1])
		return
	}
	batch := 10000
	sink := 0.0
	bad := 0
	xs := make([]float64, 1)
	cm, cp := stats(30, func() {
		for i := 0; i < batch; i++ {
			xs[0] = float64(i) * 1e-4
			if C.mtb_hm_run(9, (*C.double)(unsafe.Pointer(&xs[0])), 1, (*C.double)(unsafe.Pointer(&out[0])), 4, &n) != 1 {
				bad++
			}
			sink += out[1]
		}
	})
	_ = sink
	if bad != 0 {
		fmt.Fprintln(os.Stderr, "mtb_hm_run failed", bad)
		os.Exit(3)
	}
	row("call_mod9", cm/float64(batch), cp/float64(batch), "ns/call", out[0], out[1])
	v := data(10_000_000)
	var r C.mtb_dd
	fm, fp := stats(7, func() { r = C.mtb_dd_sum((*C.double)(unsafe.Pointer(&v[0])), C.size_t(len(v))) })
	row("ffi_dd_sum_1e7", fm/1e6, fp/1e6, "ms", float64(r.hi), float64(r.lo))
	var hi, lo float64
	nm, np := stats(7, func() { hi, lo = nativeSum(v) })
	row("native_dd_sum_1e7", nm/1e6, np/1e6, "ms", hi, lo)
}
