#!/bin/bash
# Every kernel gate in one command (Linux). Exit 0 only if all pass.
#   bash MASTER/kernel/run_checks.sh [OUTDIR] [REPEATS]
set -u
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-$(mktemp -d)}; reps=${2:-3}
mkdir -p "$out" || exit 1
fail=0
step() { echo "== $*"; }
bad() { echo "FAIL: $*"; fail=1; }
run_tests() { # dir label env...
  local d=$1 label=$2; shift 2
  for t in kernel_test kernel_regression_test kernel_oom_test kernel_deps_test kernel_deps_oom_test; do [ -x "$d/$t" ] || { bad "$label: $t missing"; return; }; done
  for i in $(seq 1 "$reps"); do
    for t in kernel_test kernel_regression_test kernel_oom_test kernel_deps_test kernel_deps_oom_test; do
      env "$@" timeout 300 "$d/$t" > "$d/$t.$i.out" 2>&1 || { bad "$label $t run $i"; grep -m3 -E "FAIL|WARNING|ERROR" "$d/$t.$i.out"; }
    done
  done
  tail -qn1 "$d"/kernel_test.1.out "$d"/kernel_regression_test.1.out "$d"/kernel_oom_test.1.out "$d"/kernel_deps_test.1.out "$d"/kernel_deps_oom_test.1.out 2>/dev/null | sed "s/^/   $label: /"
}
for cfg in "g++-14 c++20" "g++-14 c++26" "clang++ c++20" "clang++ c++26"; do
  set -- $cfg; d=$out/$1-$2
  step "build $1 $2"
  CXX=$1 STD=$2 bash "$here/build.sh" "$d" > "$d.log" 2>&1 || { bad "build $1 $2"; continue; }
  run_tests "$d" "$1 $2"
done
step "dependency chains in isolated processes (A1): submit_after must complete; sync must complete or fail recoverably; never block (124) or crash (139)"
probe() { # expected-rc n mode workers [stack-limit-kb] [bytes-per-job]
  local want=$1 n=$2 m=$3 w=$4 lim=${5:-} b=${6:-0} rc
  if [ -n "$lim" ]; then (ulimit -s "$lim"; timeout 60 "$out/g++-14-c++20/dep_chain_probe" "$n" "$m" "$w" "$b" > "$out/probe.out" 2>&1); rc=$?
  else timeout 60 "$out/g++-14-c++20/dep_chain_probe" "$n" "$m" "$w" "$b" > "$out/probe.out" 2>&1; rc=$?; fi
  case " $want " in *" $rc "*) echo "   ok rc=$rc $(head -c 70 "$out/probe.out")";; *) bad "probe n=$n $m w=$w stack=${lim:-default} rc=$rc (want $want)";; esac
}
for w in 1 2; do for n in 511 512 513 900 3000; do probe 0 "$n" after "$w"; probe "0 3" "$n" sync "$w"; done; done
probe 0 100000 after 2; probe 3 100000 sync 2
# 30 and 40 deep must complete on 256 KB stacks (review A3: a fixed 128 KB margin refused them; 99fbefd completed 30)
for n in 30 40; do probe 0 "$n" sync 2 256 4096; done
for n in 60 511 3000; do probe "0 3" "$n" sync 2 256 4096; done
for n in 30 511 3000; do probe 0 "$n" after 2 256 4096; done
step "independent-review reproducers (tests/review), each in its own process under a watchdog"
rv() { # name pattern [args]
  local n=$1 pat=$2; shift 2
  g++-14 -std=c++20 -O2 -pthread -I"$here/include" "$here/tests/review/$n.cpp" -o "$out/rv_$n" 2> "$out/rv_$n.log" || { bad "review $n: build"; return; }
  timeout 120 "$out/rv_$n" "$@" > "$out/rv_$n.out" 2>&1; local rc=$?
  if [ $rc -eq 0 ] && tr '\n' ' ' < "$out/rv_$n.out" | grep -qE "$pat" && ! grep -q HANG "$out/rv_$n.out"; then echo "   ok $n: $(tr '\n' ' ' < "$out/rv_$n.out" | cut -c1-110)"
  else bad "review $n rc=$rc: $(tr '\n' ' ' < "$out/rv_$n.out" | cut -c1-160)"; fi
}
rv r1_cycle_unreleased "O=wait_refused"
rv r2_doublecount "r2a .*: ok .*r2b .*: ok +waits_refused=0"
rv r3_waitfor_disabled "r3 wait_for: 1 \\(ok\\)"
rv r5_falsefree "limited waiter -> (wait_refused|ok)"
rv r6_depfailed_race "in 0/"
rv r7_release_race "early=0 ran!=1:0 lost=0"
rv r8_drain_depth "flat 100k chain in trampoline -> ok" 10000
rv r9_oom "lost=0 bad_accounting=0"
step "build must fail for C++17 (review D9: build errors were ignored)"
if CXX=g++-14 STD=c++17 bash "$here/build.sh" "$out/c17" > "$out/c17.log" 2>&1; then bad "C++17 build returned 0"; else echo "   ok: non-zero"; fi
step "ThreadSanitizer"
CXX=g++-14 STD=c++20 OPT="-O1 -g -fsanitize=thread" bash "$here/build.sh" "$out/tsan" > "$out/tsan.log" 2>&1 || bad "tsan build"
run_tests "$out/tsan" tsan TSAN_OPTIONS=halt_on_error=1
step "AddressSanitizer + UBSan"
CXX=g++-14 STD=c++20 OPT="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all" bash "$here/build.sh" "$out/asan" > "$out/asan.log" 2>&1 || bad "asan build"
run_tests "$out/asan" asan
[ $fail -eq 0 ] && echo "ALL CHECKS PASSED" || echo "SOME CHECKS FAILED"
exit $fail
