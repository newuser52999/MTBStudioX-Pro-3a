//! Rust caller for the cross-language suite. Links libmtb_hm.so (the one C++
//! implementation) for call_mod9 and ffi_dd_sum; native_dd_sum is an
//! independent Rust TwoSum accumulation. Same data and CSV as the C++ caller.
use std::time::Instant;

#[repr(C)]
#[derive(Clone, Copy, Default)]
struct Dd { hi: f64, lo: f64 }

#[link(name = "mtb_hm")]
extern "C" {
    fn mtb_hm_cxx_standard() -> i64;
    fn mtb_hm_run(id: u32, args: *const f64, n: usize, out: *mut f64, cap: usize, n_out: *mut usize) -> i32;
    fn mtb_dd_sum(v: *const f64, n: usize) -> Dd;
}

fn data(n: usize) -> Vec<f64> {
    (0..n).map(|i| {
        let m = ((i as u64).wrapping_mul(2654435761) % 9973) as i64 - 4986;
        (m as f64) * 2f64.powi((i % 61) as i32 - 30)
    }).collect()
}

fn native_sum(v: &[f64]) -> (f64, f64) {
    let (mut s, mut c) = (0.0f64, 0.0f64);
    for &x in v {
        let t = s + x; let bp = t - s; let e = (s - (t - bp)) + (x - bp);
        s = t; c += e;
    }
    let hi = s + c; (hi, c - (hi - s))
}

fn stats<F: FnMut()>(reps: usize, mut f: F) -> (f64, f64) {
    let mut t: Vec<f64> = (0..reps).map(|_| { let a = Instant::now(); f(); a.elapsed().as_nanos() as f64 }).collect();
    t.sort_by(|a, b| a.partial_cmp(b).unwrap());
    (t[t.len() / 2], t[(t.len() - 1).min((t.len() as f64 * 0.95) as usize)])
}

fn main() {
    let mode = std::env::args().nth(1).unwrap_or_else(|| "all".into());
    let lib = unsafe { mtb_hm_cxx_standard() };
    let row = |test: &str, med: f64, p95: f64, unit: &str, hi: f64, lo: f64| {
        println!("rust,-,{lib},{test},{med:.4},{p95:.4},{unit},{:016x},{:016x}", hi.to_bits(), lo.to_bits());
    };
    let mut out = [0f64; 4];
    let mut n = 0usize;
    if mode == "startup" {
        let x = 0.5f64;
        assert_eq!(unsafe { mtb_hm_run(9, &x, 1, out.as_mut_ptr(), 4, &mut n) }, 1);
        row("startup_call", 0., 0., "-", out[0], out[1]);
        return;
    }
    let batch = 10000usize;
    let mut sink = 0.0;
    let mut bad = 0u32;
    let (cm, cp) = stats(30, || {
        for i in 0..batch {
            let x = i as f64 * 1e-4;
            bad += (unsafe { mtb_hm_run(9, &x, 1, out.as_mut_ptr(), 4, &mut n) } != 1) as u32;
            sink += out[1];
        }
    });
    std::hint::black_box(sink);
    assert_eq!(bad, 0, "mtb_hm_run failed");
    row("call_mod9", cm / batch as f64, cp / batch as f64, "ns/call", out[0], out[1]);
    let v = data(10_000_000);
    let mut r = Dd::default();
    let (fm, fp) = stats(7, || { r = unsafe { mtb_dd_sum(v.as_ptr(), v.len()) }; });
    row("ffi_dd_sum_1e7", fm / 1e6, fp / 1e6, "ms", r.hi, r.lo);
    let mut res = (0.0, 0.0);
    // black_box on input and output: without it LLVM hoisted the repeat runs (median read 0 ms).
    let (nm, np) = stats(7, || { res = std::hint::black_box(native_sum(std::hint::black_box(&v[..]))); });
    row("native_dd_sum_1e7", nm / 1e6, np / 1e6, "ms", res.0, res.1);
}
