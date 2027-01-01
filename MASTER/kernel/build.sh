#!/bin/bash
# Build the HM 2.5 / AML V10 objects and the kernel benches and tests for one
# compiler and language mode, using the same flags as Handoff/worker.sh.
#   CXX=g++-14 STD=c++26 bash MASTER/kernel/build.sh OUTDIR
set -eu
# Every background compile is waited on by PID; any failure fails the script
# (a bare `wait` returned 0 even when compiles failed).
pids=()
waitall() { local rc=0; for p in "${pids[@]}"; do wait "$p" || rc=1; done; pids=(); [ $rc -eq 0 ] || { echo "build failed" >&2; exit 1; }; }
cd "$(dirname "$0")/.."
root="$PWD"
out=${1:?output directory}
mkdir -p "$out"
CXX=${CXX:-g++}
STD=${STD:-c++20}
OPT=${OPT:--O2}
h=$root/source/packages/hybrid_intelligence
w=$root/source/MTB_AI_5/MASTER280/Source/WindowsNext
a=$w/HM_AML_V10
k=$root/kernel
flags=(-std=$STD $OPT -fno-fast-math -ffp-contract=off -pthread -DMTB_HM_AML_V10=1 -DMTB_HAS_HIP=0
       -I$h/h25/include -I$h/patch40/include -I$h/hm25 -I$a -I$a/native/include -I$a/adaptive/include
       -I$w/Source/Core -I$k/include)
obj=$out/obj
rm -rf "$obj"; mkdir -p "$obj"; rm -f "$out"/*_test "$out"/*_bench "$out/libhm.a"  # no stale results
srcs=("$h"/h25/src/fast_math.cpp "$h"/h25/src/guarded_math.cpp "$h"/h25/src/mtb_math_router.cpp
      "$h"/patch40/src/precise_math_c.cpp "$a"/runtime.cpp "$a"/solver_bridge.cpp
      "$a"/adaptive/src/core.cpp "$a"/adaptive/src/preconditioners.cpp "$a"/adaptive/src/solvers.cpp
      "$k"/lang/hm_capi.cpp)
for s in "${srcs[@]}"; do "$CXX" "${flags[@]}" -c "$s" -o "$obj/$(basename "$s" .cpp).o" & pids+=($!); done
waitall
ar rcs "$out/libhm.a" "$obj"/*.o
for t in "$k"/bench/*.cpp "$k"/tests/*.cpp; do
  [ -e "$t" ] || continue
  "$CXX" "${flags[@]}" "$t" "$out/libhm.a" -o "$out/$(basename "$t" .cpp)" & pids+=($!)
done
waitall
{ "$CXX" --version | head -1; echo "flags: ${flags[*]}"
  echo '__cplusplus' | "$CXX" -std=$STD -x c++ -E -P - | tail -1 | sed 's/^/__cplusplus=/'; } > "$out/toolchain.txt"
cat "$out/toolchain.txt"
