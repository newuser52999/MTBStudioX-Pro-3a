#![cfg(feature="aml-v10")]
use mtb_precise::aml::*;
#[test]
fn extremes(){
    assert_eq!(log_pair(f64::NEG_INFINITY,f64::NEG_INFINITY),f64::NEG_INFINITY);
    assert_eq!(log_pair(0.,-40.),(-40f64).exp());
    assert!(log_pair(f64::NAN,1.).is_nan());
    assert_eq!(singular_pair([1e100,0.,0.,1e-290]),Some([1e100,1e-290]));
    assert_eq!(singular_pair([1.,2.,2.,4.]).unwrap()[1],0.);
    assert!(singular_pair([0.,0.,0.,f64::INFINITY]).is_none());
}
#[test]
fn rotations(){
    for i in 1..=4096{
        let t=i as f64/4096.;
        let (s,c)=t.sin_cos();
        let pair=singular_pair([3.*c,-s,3.*s,c]).unwrap();
        assert!((pair[0]-3.).abs()<3e-15 && (pair[1]-1.).abs()<1e-15);
    }
}

#[test]
fn dense_scaling_boundary() {
    for e in [-257,-256,0,254,255,256,257] {
        let t=2f64.powi(e);
        let pair=singular_pair([t,t,t,-t]).unwrap();
        for s in pair {assert!((s/t-2f64.sqrt()).abs()<1e-15);}
        assert_eq!(singular_pair([t,t,t,t]).unwrap()[1],0.);
        let near=singular_pair([t,t,t,t*(1.+f64::EPSILON)]).unwrap();
        assert!((near[1]/t/(f64::EPSILON/2.)-1.).abs()<1e-15);
    }
}

#[test]
fn triangular_scaling_and_permutations() {
    // All four orientations have the same singular values. Include a tie
    // and both adjacent binary64 values on opposite sides of the switch.
    for exponent in [-900,-256,0,256,900] {
        let unit=2f64.powi(exponent);
        let small=unit*0.25;
        for off in [unit*0.5,f64::from_bits(unit.to_bits()-1),unit,
                    f64::from_bits(unit.to_bits()+1),unit*4.] {
            let expected=singular_pair([unit,off,0.,small]).unwrap();
            for matrix in [[unit,0.,off,small],[0.,unit,small,off],
                           [off,small,unit,0.],[small,-off,0.,-unit]] {
                let got=singular_pair(matrix).unwrap();
                assert_eq!(got,expected);
                assert!(((got[0]/unit)*(got[1]/unit)-0.25).abs()<5e-16);
            }
        }
    }
    assert_eq!(singular_pair([0.;4]),Some([0.,0.]));
    assert_eq!(singular_pair([0.,-3.,0.,4.]),Some([5.,0.]));
}
