#!/bin/bash
# Cross-language suite: C++20, C++26, Rust, Go and Python callers against the
# C++20 and C++26 builds of the one maths library.
#   bash MASTER/kernel/lang/run_lang.sh OUTDIR     (CXX defaults to g++-14)
# Writes OUTDIR/lang.csv (steady state), OUTDIR/startup.csv, OUTDIR/accuracy.csv.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${1:?output directory}; mkdir -p "$out"
CXX=${CXX:-g++-14}
inc=$root/source/packages/hybrid_intelligence/patch40/include
for s in c++20 c++26; do CXX=$CXX STD=$s bash "$here/build_libs.sh" "$out/lib-$s" > /dev/null; done
# Callers
for cs in c++20 c++26; do
  for ls in c++20 c++26; do
    "$CXX" -std=$cs -O2 -fno-fast-math -ffp-contract=off -I"$inc" "$here/cpp/lang_bench.cpp" \
      -L"$out/lib-$ls" -lmtb_hm -Wl,-rpath,"$out/lib-$ls" -o "$out/cpp-$cs-lib-$ls"
  done
done
for ls in c++20 c++26; do
  (cd "$here/rust" && RUSTFLAGS="-L $out/lib-$ls -C link-arg=-Wl,-rpath,$out/lib-$ls" \
     CARGO_TARGET_DIR="$out/rust-$ls" cargo +1.101.0 build -q --release --offline)
  cp "$out/rust-$ls/release/mtb_kernel_lang_bench" "$out/rust-lib-$ls"
  (cd "$here/go" && CGO_LDFLAGS="-L$out/lib-$ls -Wl,-rpath,$out/lib-$ls" GOFLAGS=-mod=mod go build -o "$out/go-lib-$ls" .)
done
echo "lang,caller_std,lib_std,test,median,p95,unit,hi_hex,lo_hex" > "$out/lang.csv"
echo "binary,median_ms,p95_ms" > "$out/startup.csv"
run() { # name, command...
  local name=$1; shift
  "$@" all >> "$out/lang.csv"
  local t=()
  for i in $(seq 1 21); do
    local a=$(date +%s%N); "$@" startup > /dev/null; local b=$(date +%s%N)
    t+=($(( (b - a) / 1000 )))
  done
  printf '%s\n' "${t[@]}" | sort -n | awk -v n="$name" '{v[NR]=$1} END{printf "%s,%.3f,%.3f\n", n, v[int((NR+1)/2)]/1000, v[int(NR*0.95)]/1000}' >> "$out/startup.csv"
}
for cs in c++20 c++26; do for ls in c++20 c++26; do run "cpp-$cs-lib-$ls" "$out/cpp-$cs-lib-$ls"; done; done
for ls in c++20 c++26; do
  run "rust-lib-$ls" "$out/rust-lib-$ls"
  run "go-lib-$ls" "$out/go-lib-$ls"
  run "python-lib-$ls" python3 -B "$here/python/lang_bench.py" "$out/lib-$ls/libmtb_hm.so"
done
python3 -B "$here/accuracy.py" "$out/lang.csv" > "$out/accuracy.csv"
cat "$out/lang.csv" "$out/startup.csv" "$out/accuracy.csv"
