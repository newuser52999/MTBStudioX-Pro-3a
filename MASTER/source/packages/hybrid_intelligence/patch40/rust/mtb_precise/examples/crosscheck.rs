// Prints results for fixed inputs so they can be compared with C++ bit for bit.
use mtb_precise::Dd;
fn main() {
    for i in 1..=2000i64 {
        let x = Dd::from_parts((i as f64) * 0.37 + 1.0 / (i as f64), (i as f64) * 1e-18);
        let y = Dd::from_parts(1.0 + (i % 17) as f64 * 0.11, -1e-17);
        let r = [x + y, x * y, x / y, x.sqrt(), (x / Dd::new(500.0)).exp(), x.ln(),
                 (x / Dd::new(1e6)).exp_m1(), (x / Dd::new(1e6)).ln_1p(), y.powi(i % 41 - 20), x.hypot(y)];
        let s: Vec<String> = r.iter().map(|d| format!("{:016x}{:016x}", d.hi.to_bits(), d.lo.to_bits())).collect();
        println!("{}", s.join(" "));
    }
}
