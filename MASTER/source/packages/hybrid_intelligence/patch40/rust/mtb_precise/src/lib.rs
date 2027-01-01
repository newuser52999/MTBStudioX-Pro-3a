//! MTB Patch 40 double-double maths (about 32 significant digits) for Rust.
//!
//! This crate does not re-implement any maths: every operation calls the one
//! C++20 implementation in `patch40/include/mtbx/hi/precise_math.hpp` through
//! its C interface, so C++ and Rust always give bit-identical results.
#![deny(missing_docs)]
use std::ops::{Add, Div, Mul, Neg, Sub};

/// A double-double number: value = `hi + lo`, with `|lo| <= ulp(hi)/2`.
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Dd {
    /// Leading part.
    pub hi: f64,
    /// Trailing correction.
    pub lo: f64,
}

mod ffi {
    use super::Dd;
    extern "C" {
        pub fn mtb_dd_add(a: Dd, b: Dd) -> Dd;
        pub fn mtb_dd_sub(a: Dd, b: Dd) -> Dd;
        pub fn mtb_dd_mul(a: Dd, b: Dd) -> Dd;
        pub fn mtb_dd_div(a: Dd, b: Dd) -> Dd;
        pub fn mtb_dd_sqrt(a: Dd) -> Dd;
        pub fn mtb_dd_exp(a: Dd) -> Dd;
        pub fn mtb_dd_log(a: Dd) -> Dd;
        pub fn mtb_dd_expm1(a: Dd) -> Dd;
        pub fn mtb_dd_log1p(a: Dd) -> Dd;
        pub fn mtb_dd_powi(base: Dd, n: i64) -> Dd;
        pub fn mtb_dd_pow(base: Dd, e: Dd) -> Dd;
        pub fn mtb_dd_hypot(a: Dd, b: Dd) -> Dd;
        pub fn mtb_dd_norm2(v: *const f64, n: usize) -> Dd;
        pub fn mtb_dd_sum(v: *const f64, n: usize) -> Dd;
        pub fn mtb_dd_dot(a: *const f64, b: *const f64, n: usize) -> Dd;
        pub fn mtb_dd_to_string(a: Dd, digits: i32, out: *mut u8, cap: usize) -> usize;
    }
}

impl Dd {
    /// From one `f64` (exact).
    pub const fn new(x: f64) -> Self { Dd { hi: x, lo: 0.0 } }
    /// From both parts as stored.
    pub const fn from_parts(hi: f64, lo: f64) -> Self { Dd { hi, lo } }
    /// Square root. Negative input gives NaN.
    pub fn sqrt(self) -> Self { unsafe { ffi::mtb_dd_sqrt(self) } }
    /// e^x.
    pub fn exp(self) -> Self { unsafe { ffi::mtb_dd_exp(self) } }
    /// Natural log. Zero or negative input gives NaN (library convention).
    pub fn ln(self) -> Self { unsafe { ffi::mtb_dd_log(self) } }
    /// e^x - 1, accurate for tiny x.
    pub fn exp_m1(self) -> Self { unsafe { ffi::mtb_dd_expm1(self) } }
    /// ln(1 + x), accurate for tiny x. x <= -1 gives NaN.
    pub fn ln_1p(self) -> Self { unsafe { ffi::mtb_dd_log1p(self) } }
    /// Integer power.
    pub fn powi(self, n: i64) -> Self { unsafe { ffi::mtb_dd_powi(self, n) } }
    /// Real power (positive base).
    pub fn powf(self, e: Dd) -> Self { unsafe { ffi::mtb_dd_pow(self, e) } }
    /// sqrt(self^2 + other^2) without intermediate overflow or underflow.
    pub fn hypot(self, other: Dd) -> Self { unsafe { ffi::mtb_dd_hypot(self, other) } }
    /// Absolute value.
    pub fn abs(self) -> Self { if self.hi < 0.0 { -self } else { self } }
    /// Decimal text with 1..=34 significant digits.
    pub fn to_string_digits(self, digits: i32) -> String {
        let mut buf = [0u8; 64];
        let n = unsafe { ffi::mtb_dd_to_string(self, digits, buf.as_mut_ptr(), buf.len()) };
        String::from_utf8_lossy(&buf[..n.min(buf.len() - 1)]).into_owned()
    }
    /// Relative error of `self` against `want` (for checks).
    pub fn rel_err(self, want: Dd) -> f64 {
        let d = self - want;
        if want.hi == 0.0 { d.hi.abs() } else { (d.hi / want.hi).abs() }
    }
}

impl Add for Dd { type Output = Dd; fn add(self, b: Dd) -> Dd { unsafe { ffi::mtb_dd_add(self, b) } } }
impl Sub for Dd { type Output = Dd; fn sub(self, b: Dd) -> Dd { unsafe { ffi::mtb_dd_sub(self, b) } } }
impl Mul for Dd { type Output = Dd; fn mul(self, b: Dd) -> Dd { unsafe { ffi::mtb_dd_mul(self, b) } } }
impl Div for Dd { type Output = Dd; fn div(self, b: Dd) -> Dd { unsafe { ffi::mtb_dd_div(self, b) } } }
impl Neg for Dd { type Output = Dd; fn neg(self) -> Dd { Dd { hi: -self.hi, lo: -self.lo } } }
impl From<f64> for Dd { fn from(x: f64) -> Dd { Dd::new(x) } }
impl std::fmt::Display for Dd {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result { f.write_str(&self.to_string_digits(32)) }
}

/// Exact binary accumulation of products, rounded to double-double. Uses the shorter length.
pub fn dot(a: &[f64], b: &[f64]) -> Dd {
    let n = a.len().min(b.len());
    unsafe { ffi::mtb_dd_dot(a.as_ptr(), b.as_ptr(), n) }
}
/// Exact binary accumulation of inputs, rounded to double-double.
pub fn sum(v: &[f64]) -> Dd { unsafe { ffi::mtb_dd_sum(v.as_ptr(), v.len()) } }
/// Euclidean norm without intermediate overflow or underflow.
pub fn norm2(v: &[f64]) -> Dd { unsafe { ffi::mtb_dd_norm2(v.as_ptr(), v.len()) } }

/// sqrt(2) to double-double precision.
pub const SQRT2: Dd = Dd::from_parts(1.4142135623730951, -9.667293313452913e-17);
/// e to double-double precision.
pub const E: Dd = Dd::from_parts(2.718281828459045, 1.4456468917292502e-16);
/// ln 2 to double-double precision.
pub const LN2: Dd = Dd::from_parts(0.6931471805599453, 2.3190468138462996e-17);
/// pi to double-double precision.
pub const PI: Dd = Dd::from_parts(3.141592653589793, 1.2246467991473532e-16);

/// Optional HM AML V10 bindings to the MASTER runtime.
#[cfg(feature="aml-v10")]
pub mod aml {
    extern "C" {
        fn mtb_aml_log_pair(x:f64,y:f64)->f64;
        fn mtb_aml_singular_pair(a:f64,b:f64,c:f64,d:f64,out:*mut f64)->i32;
    }
    /// Natural log of the sum of two exponentials.
    pub fn log_pair(x:f64,y:f64)->f64 {
        // The native function takes values only and cannot throw.
        unsafe {mtb_aml_log_pair(x,y)}
    }
    /// Descending singular values of a row-major matrix, or None on range failure.
    pub fn singular_pair([a,b,c,d]:[f64;4])->Option<[f64;2]> {
        let mut out=[0.;2];
        // The C function writes exactly two doubles on success, without retaining the pointer.
        let ok=unsafe {mtb_aml_singular_pair(a,b,c,d,out.as_mut_ptr())};
        (ok==1).then_some(out)
    }
}
