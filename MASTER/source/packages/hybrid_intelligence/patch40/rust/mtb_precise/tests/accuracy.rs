use mtb_precise::{dot, norm2, sum, Dd, E, LN2, SQRT2};

#[test]
fn constants_and_core() {
    assert!(Dd::new(2.0).sqrt().rel_err(SQRT2) < 1e-30);
    assert!(Dd::new(1.0).exp().rel_err(E) < 1e-30);
    assert!(Dd::new(2.0).ln().rel_err(LN2) < 1e-30);
    assert!((Dd::new(1.0) / Dd::new(3.0) * Dd::new(3.0)).rel_err(Dd::new(1.0)) < 1e-31);
    assert_eq!(SQRT2.to_string_digits(32), "1.4142135623730950488016887242097e+00");
}

#[test]
fn near_zero_and_lengths() {
    // expm1/log1p at 2^-70 equal x + x^2/2 and x - x^2/2 to DD precision
    let x = Dd::new(f64::powi(2.0, -70));
    let x2h = Dd::new(f64::powi(2.0, -141));
    assert!(x.exp_m1().rel_err(x + x2h) < 1e-30);
    assert!(x.ln_1p().rel_err(x - x2h) < 1e-30);
    let big = Dd::new(f64::powi(2.0, 1000));
    let h = big.hypot(big);
    assert!(h.hi.is_finite() && h.rel_err(big * SQRT2) < 1e-30);
    assert!(norm2(&[3e300, 4e300]).rel_err(Dd::new(5e300)) < 1e-30);
}

#[test]
fn sums_keep_digits() {
    assert_eq!(sum(&[1e16, 1.0, -1e16]).hi, 1.0);
    assert_eq!(dot(&[1e16, 1.0, -1e16], &[1.0, 1.0, 1.0]).hi, 1.0);
}

#[test]
fn special_values() {
    assert!(Dd::new(-1.0).sqrt().hi.is_nan());
    assert!(Dd::new(0.0).ln().hi.is_nan());
    assert!(Dd::new(-1.0).ln_1p().hi.is_nan());
    assert!(Dd::new(800.0).exp().hi.is_infinite());
}

#[test]
fn h24_extreme_range_and_cancellation() {
    use mtb_precise::{Dd, sum, dot, norm2};
    let m = f64::MAX;
    let t = f64::from_bits(1);
    assert_eq!(sum(&[m, m, -m]), Dd::new(m));
    assert_eq!(sum(&[1e300, 1e100, 1.0, -1e300, -1e100]), Dd::new(1.0));
    assert_eq!(dot(&[m, m, 1.0], &[2.0, -2.0, 1.0]), Dd::new(1.0));
    assert_eq!(dot(&[t, t], &[0.5, 0.5]), Dd::new(t));
    assert_eq!(Dd::new(t).ln_1p(), Dd::new(t));
    let ov = Dd::new(710.0).exp_m1();
    assert_eq!(ov.hi, f64::INFINITY);
    assert_eq!(ov.lo, 0.0);
    let nv = norm2(&[m, m]);
    assert_eq!(nv.hi, f64::INFINITY);
    assert_eq!(nv.lo, 0.0);
}
