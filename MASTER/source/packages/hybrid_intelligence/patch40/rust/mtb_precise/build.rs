// Links the C interface of Patch 40 (the single C++ maths implementation).
// Preferred: CMake builds the static library `mtb_hi_precise_math_c` and passes
// its folder in MTB_PRECISE_LIB_DIR. Otherwise this script compiles the one
// .cpp file with the system C++ compiler (c++ / g++ / clang++, or cl.exe in a
// Visual Studio developer prompt). No crates are downloaded.
use std::env;
use std::path::PathBuf;
use std::process::Command;

fn main() {
    let compiler = env::var_os("RUSTC").expect("Cargo must provide RUSTC");
    let version = Command::new(compiler).arg("--version").output()
        .expect("Cannot query rustc");
    let banner = String::from_utf8_lossy(&version.stdout);
    assert!(version.status.success() && banner.split_whitespace().take(2)
        .eq(["rustc", "1.101.0"]), "MASTER requires rustc 1.101.0, got {banner}");

    println!("cargo:rerun-if-env-changed=MTB_AML_LIB_DIR");
    if env::var_os("CARGO_FEATURE_AML_V10").is_some() {
        let dir=env::var("MTB_AML_LIB_DIR").expect("Set MTB_AML_LIB_DIR to the built hm_aml_runtime archive directory");
        println!("cargo:rerun-if-changed={dir}");
        println!("cargo:rustc-link-search=native={dir}");
        println!("cargo:rustc-link-lib=static=hm_aml_runtime");
    }
    println!("cargo:rerun-if-env-changed=MTB_PRECISE_LIB_DIR");
    println!("cargo:rerun-if-changed=../../src/precise_math_c.cpp");
    println!("cargo:rerun-if-changed=../../include/mtbx/hi/precise_math.hpp");
    println!("cargo:rerun-if-changed=../../include/mtbx/hi/precise_math_c.h");
    let target = env::var("TARGET").unwrap_or_default();
    let msvc = target.contains("msvc");
    if let Ok(dir) = env::var("MTB_PRECISE_LIB_DIR") {
        println!("cargo:rustc-link-search=native={dir}");
        println!("cargo:rustc-link-lib=static=mtb_hi_precise_math_c");
        if !msvc { link_cpp_runtime(&target); }
        return;
    }
    let manifest = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let root = manifest.join("../..").canonicalize().expect("patch40 folder");
    let src = root.join("src/precise_math_c.cpp");
    let inc = root.join("include");
    let out = PathBuf::from(env::var("OUT_DIR").unwrap());
    if msvc {
        let obj = out.join("precise_math_c.obj");
        let lib = out.join("mtb_hi_precise_math_c.lib");
        run(Command::new("cl").args(["/nologo", "/std:c++20", "/O2", "/EHsc", "/fp:precise", "/MD", "/c"])
            .arg(format!("/I{}", inc.display())).arg(&src).arg(format!("/Fo{}", obj.display())));
        run(Command::new("lib").arg("/nologo").arg(format!("/OUT:{}", lib.display())).arg(&obj));
    } else {
        let cxx = env::var("CXX").unwrap_or_else(|_| "c++".into());
        let obj = out.join("precise_math_c.o");
        let lib = out.join("libmtb_hi_precise_math_c.a");
        run(Command::new(&cxx).args(["-std=c++20", "-O2", "-fno-fast-math", "-ffp-contract=off", "-fPIC", "-c"])
            .arg("-I").arg(&inc).arg(&src).arg("-o").arg(&obj));
        run(Command::new(env::var("AR").unwrap_or_else(|_| "ar".into())).arg("crs").arg(&lib).arg(&obj));
        link_cpp_runtime(&target);
    }
    println!("cargo:rustc-link-search=native={}", out.display());
    println!("cargo:rustc-link-lib=static=mtb_hi_precise_math_c");
}

fn link_cpp_runtime(target: &str) {
    if target.contains("apple") { println!("cargo:rustc-link-lib=c++"); }
    else { println!("cargo:rustc-link-lib=stdc++"); }
}

fn run(cmd: &mut Command) {
    let status = cmd.status().unwrap_or_else(|e| panic!("could not run {cmd:?}: {e}"));
    assert!(status.success(), "command failed: {cmd:?}");
}
