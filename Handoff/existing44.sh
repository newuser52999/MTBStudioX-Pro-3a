#!/bin/bash
set -euxo pipefail
w=source/MTB_AI_5/MASTER280/Source/WindowsNext
h=source/packages/hybrid_intelligence
a=$w/HM_AML_V10
flags=(-std=c++20 -O1 -ffp-contract=off -pthread -DMTB_HM_AML_V10=1 -I"$w/Source/Core" -I"$a/native/include" -I"$a/adaptive/include" -I"$h/hm25" -I"$h/h25/include" -I"$h/patch40/include")
timeout -k 2s 80s g++ "${flags[@]}" "$w/Tests/game_ai_live.cpp" "$h/h25/src/fast_math.cpp" "$h/h25/src/guarded_math.cpp" "$h/h25/src/mtb_math_router.cpp" "$h/patch40/src/precise_math_c.cpp" "$a/runtime.cpp" "$a/solver_bridge.cpp" "$a/pair_api.cpp" "$a/adaptive/src/core.cpp" "$a/adaptive/src/preconditioners.cpp" "$a/adaptive/src/solvers.cpp" -o "$1/game_ai_live"
for profile in {0..5}; do timeout -k 2s 10s "$1/game_ai_live" "$profile" 1; done
