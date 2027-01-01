#!/bin/bash
set -eu
cd "$(dirname "$0")/../MASTER"
root="$PWD"
h=$root/source/packages/hybrid_intelligence
w=$root/source/MTB_AI_5/MASTER280/Source/WindowsNext
a=$w/HM_AML_V10
b=$(mktemp -d)
trap 'rm -rf "$b"' EXIT
cd "$b"
flags=(-std=c++20 -O2 -fno-fast-math -ffp-contract=off -pthread -DMTB_HM_AML_V10=1 -DMTB_HAS_HIP=0 -I$h/h25/include -I$h/patch40/include -I$h/hm25 -I$a -I$a/native/include -I$a/adaptive/include -I$w/Source/Core)
gcc "$root/performance/peak.c" -o peak
g++ "${flags[@]}" -c "$h"/h25/src/*.cpp "$h"/patch40/src/precise_math_c.cpp "$a"/{runtime,solver_bridge}.cpp "$a"/adaptive/src/{core,preconditioners,solvers}.cpp
g++ "${flags[@]}" "$h/h26/src/ai_worker.cpp" *.o -o worker
./peak "$(which python3)" -B "$h/h26/tests/test_adapter.py" "$b/worker"
python3 -B "$root/verify.py" "$b/worker"
