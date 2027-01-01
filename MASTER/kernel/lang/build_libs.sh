#!/bin/bash
# Build the one C++ maths implementation for foreign callers, per language mode.
#   CXX=g++-14 STD=c++26 bash MASTER/kernel/lang/build_libs.sh OUTDIR
# OUTDIR/libmtb_hm.so                   C ABI (hm_capi.cpp + precise_math_c + AML runtime)
# OUTDIR/libmtb_hi_precise_math_c.a     for the existing mtb_precise Rust crate
# OUTDIR/libhm_aml_runtime.a            for mtb_precise --features aml-v10
set -eu
# Every background compile is waited on by PID; any failure fails the script
# (a bare `wait` returned 0 even when compiles failed).
pids=()
waitall() { local rc=0; for p in "${pids[@]}"; do wait "$p" || rc=1; done; pids=(); [ $rc -eq 0 ] || { echo "build failed" >&2; exit 1; }; }
cd "$(dirname "$0")/../.."
root="$PWD"
out=${1:?output directory}; mkdir -p "$out/obj"
CXX=${CXX:-g++}; STD=${STD:-c++20}
h=$root/source/packages/hybrid_intelligence
w=$root/source/MTB_AI_5/MASTER280/Source/WindowsNext
a=$w/HM_AML_V10
flags=(-std=$STD -O2 -fPIC -fno-fast-math -ffp-contract=off -pthread -DMTB_HM_AML_V10=1 -DMTB_HAS_HIP=0
       -I$h/h25/include -I$h/patch40/include -I$h/hm25 -I$a -I$a/native/include -I$a/adaptive/include -I$w/Source/Core)
aml=("$a"/runtime.cpp "$a"/solver_bridge.cpp "$a"/pair_api.cpp "$a"/adaptive/src/core.cpp
     "$a"/adaptive/src/preconditioners.cpp "$a"/adaptive/src/solvers.cpp)
for s in "${aml[@]}" "$h"/patch40/src/precise_math_c.cpp "$root"/kernel/lang/hm_capi.cpp; do
  "$CXX" "${flags[@]}" -c "$s" -o "$out/obj/$(basename "$s" .cpp).o" & pids+=($!)
done
waitall
ar crs "$out/libmtb_hi_precise_math_c.a" "$out/obj/precise_math_c.o"
ar crs "$out/libhm_aml_runtime.a" "$out"/obj/{runtime,solver_bridge,pair_api,core,preconditioners,solvers}.o
"$CXX" -shared -pthread "$out"/obj/*.o -o "$out/libmtb_hm.so"
echo "$("$CXX" --version | head -1) -std=$STD" > "$out/toolchain.txt"
cat "$out/toolchain.txt"
