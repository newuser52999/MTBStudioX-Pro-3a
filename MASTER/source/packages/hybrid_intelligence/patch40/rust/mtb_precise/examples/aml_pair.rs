//! Measure the optional Rust caller and verify finite accumulated results.
#[cfg(feature = "aml-v10")]
fn main() {
    use mtb_precise::aml::{log_pair,singular_pair};
    use std::{hint::black_box,time::Instant};
    for probe in ["log","tri","dense"] {
        let count=if probe=="log" {1500000} else {150000};
        let mut sum=0.0;
        let start=Instant::now();
        for i in 1..=count {
            let x=black_box((i%1024+1) as f64/1024.);
            sum+=if probe=="log" {log_pair(0.,-x*60.)} else {
                let [a,b]=singular_pair([x,2.,if probe=="tri"{0.}else{3.},4.]).unwrap();
                a+b
            };
        }
        assert!(sum.is_finite());
        println!("{} {} {:.17}",probe,start.elapsed().as_secs_f64()*1e9/count as f64,sum);
    }
}
#[cfg(not(feature = "aml-v10"))]
fn main(){ eprintln!("Enable aml-v10 to run this probe"); }
