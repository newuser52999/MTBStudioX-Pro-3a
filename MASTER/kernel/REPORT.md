# MTB Adaptive Kernel 1.0 — R13 CP44 report

Branch `claude/adaptive-kernel-r13-cp44` in MTBStudioX-Pro-3a.
Base `r13/cp44-kernel` @ `63581ac40f0e241f7b148e09578ecf662c4b38a374bb5f19cedffa5362d7eea0`
(SHA256SUMS: 961 entries, all verified). Every change is under `MASTER/kernel/`; nothing
outside it was modified (`git diff --name-only 63581ac HEAD`).

All measurements here were taken on a **cloud Linux VM: Intel Xeon @ 2.60 GHz, 2 vCPU,
8 GB RAM** (see `results/linux-cloud-xeon-2vcpu/machine.txt`). None were taken on the
Ryzen AI 9 HX 470 / Radeon 890M / XDNA 2. Windows, DirectX 12, Vulkan, HIP and NPU are
**not tested**.

## 1. Status

| Area | Status | Evidence |
|---|---|---|
| README baseline (before and after changes) | **Completed** | AML 20/20 (max abs err 2.509e-14), 6/6 adapter tests, 15/15 decimal, 6 profiles; identical hashes before and after |
| Opt-in kernel (worker budget, bounded queues, frame priority, cancellation, deadlines, overload, failure capture, memory admission, deterministic reduce, bounded cache) | **Completed (Linux)** | `bash MASTER/kernel/run_checks.sh`: `kernel_test` 159/159 and `kernel_regression_test` 58/58, `kernel_oom_test` 3/3 on g++-14 and clang 18 in C++20 and C++26, under TSan and under ASan/UBSan, 3 repeats each; the C++17 build must fail, and does |
| Frame protection under background load | **Completed (Linux, synthetic 120 Hz loop)** | 0 hitches with the kernel vs 8–14 per 5 s with one thread per job (§4) |
| C++20 / C++26 / Rust / Go / Python | **Completed (Linux)** | bit-identical results in all 28 comparable rows (§5) |
| HM 2.5 below 2^-10,000,000 (offline) | **Completed for 8 cases** | independent GMP/MPFR check; §6 |
| Independent review, round 1 | **Completed: 11 defects found and fixed** | each fix has a regression check (§8) |
| Independent review, round 2 (of the fixes) | **Completed: 3 deadlocks (N1–N3) and 5 minor issues found and fixed; D1 check strengthened; D9 check automated** | §8 |
| Independent review, round 3 (help-while-waiting) | **Completed: 1 HIGH use-after-free and 5 other issues found and fixed; 2 documented as limits** | §8 |
| Independent review, round 4 (round-3 fixes) | **Completed: 2 Medium and 2 Low defects fixed; 1 documented as a limit; 2000-iteration cross-kernel stress clean** | §8 |
| Independent review, round 5 (round-4 fixes) | **Completed: 1 Medium and 1 Low defect fixed; 2000-iteration stress clean under ASan and TSan. The round-5 fixes themselves have not been independently re-reviewed** | §8 |
| Windows 11 build, DX12/Vulkan/HIP, NPU, Radeon 890M, real frame/audio/input threads | **Blocked** (no hardware or Windows here) | §10 |
| Integration into the desktop app / MASTER scheduler | **Proposed** | §11 |

## 2. Reproduce

From the repository root on Linux (GCC 14, clang 18, Rust 1.101.0, Go 1.27, Python 3.13 + gmpy2):

    sha256sum -c SHA256SUMS --quiet
    bash Handoff/worker.sh
    out=$(mktemp -d); (cd MASTER && bash ../Handoff/existing44.sh "$out")

    # kernel tests and benches, per compiler and language mode
    CXX=g++-14 STD=c++20 bash MASTER/kernel/build.sh /tmp/k20
    CXX=g++-14 STD=c++26 bash MASTER/kernel/build.sh /tmp/k26
    /tmp/k20/kernel_test && /tmp/k20/kernel_regression_test
    CXX=g++-14 STD=c++20 OPT="-O1 -g -fsanitize=thread" bash MASTER/kernel/build.sh /tmp/ktsan
    /tmp/k20/aml_modules_bench 5000        # small real-time calls
    /tmp/k20/grid_batch_bench 5            # large batches
    /tmp/k20/frame_impact_bench kernel 5 1 # also: none | thread | existing

    bash MASTER/kernel/lang/run_lang.sh /tmp/lang     # five-language suite
    python3 -B MASTER/kernel/precision/extreme_check.py 3010310 1800   # ~30 min

`build.sh` and `lang/build_libs.sh` now fail when any compile fails (review defect D9).
The README asks for GCC 14; the baseline was run with both GCC 13.3 and GCC 14.2 with identical results.

## 3. Audit findings (before coding)

* No shared worker budget existed. `math10::submit_grid` is a single slot and throws
  `"grid worker busy"` on a second call; `BackgroundJob` starts one `std::thread` per job.
  Nothing bounds total threads, so concurrent subsystems oversubscribe the CPU.
* `UmaMemoryBudget` (atomic, 24 GB default) is thread-safe; `grid()` is safe to call concurrently.
* The HM 2.5 router (`h25/mtb_math_router.cpp`) already forbids non-FastRT tiers when
  `realtime` is set; the kernel does not change routing.
* Modules 7, 9 and 13 already have dedicated checked fast paths in `runtime.cpp::run()`.
  Measured 30–110 ns per call: **no slowdown reproduced** here.
* Module 17 is bimodal, about 190 ns or about 510 ns depending on the process, under every
  compiler and language mode. It is not a C++26 effect. Cause not yet found (see risks).
* `MASTER cross-check False` in `worker.sh` output means the desktop CLI is not in the
  public subset, so the CLI cross-check is skipped (missing dependency, not a failure).

## 4. Kernel: design, flag, rollback

Headers: `include/mtb/kernel/adaptive_kernel.hpp`, `bounded_cache.hpp`, `aml_kernel.hpp` (C++20).

* **Opt-in:** `Config::enabled=false` by default, or `MTB_ADAPTIVE_KERNEL=1`
  (`MTB_KERNEL_WORKERS=N`). When disabled, every `submit()` runs on the caller's thread,
  which is the existing path.
* **Budget:** workers = hardware threads − `reserved_threads` (default 2, left for render,
  physics, audio and input). On the HX 470 (24 threads) that gives 22 workers.
* **Queues:** FrameCritical / Interactive / Background, each bounded (64/256/1024). With two
  or more workers, worker 0 runs **FrameCritical only**. FrameCritical is never rejected:
  if its queue is full it runs on the caller.
* **Waiting:** on a worker thread, `Ticket::wait()` runs the awaited job itself if it has not
  started, so jobs that depend on other jobs cannot deadlock on busy or reserved workers.
* **Cancellation:** `std::stop_token`, checked at submit and at dequeue. A running job must
  poll its own token. Deadlines are checked at dequeue.
* **Overload:** Reject or RunInline per job. Background memory admission counts estimates
  already admitted but not yet finished, and the arithmetic saturates.
* **Failure recovery:** exceptions become `Status::Failed` and the worker keeps running. If
  thread creation fails, the kernel keeps the threads that started; with zero it runs inline.
* **Determinism:** `deterministic_reduce` chunks by `n` and `grain` only and combines in
  chunk order, so results are bitwise identical for 0–16 workers (tested).
* **Cache:** LRU with a byte limit and generation invalidation. AML grid results are keyed
  by the full RHS (exact equality, no hash-collision risk). Off unless `cache_bytes > 0`.
* **Rollback:** unset the flag (inline path), or don't include the headers. The unchanged
  `math10::submit_grid` remains the fallback. Reverting the branch removes only `MASTER/kernel/`.

### Small calls (ns per call, median / p95, single thread, warm)

| Module | cold ns | g++14 C++20 med/p95 | g++14 C++26 | clang18 C++20 | clang18 C++26 |
|---|---|---|---|---|---|
| 1 | 1041 | 62 / 99 | 62 / 98 | 53 / 56 | 54 / 55 |
| 2 | 231 | 34 / 50 | 32 / 33 | 31 / 33 | 31 / 32 |
| 3 | 227 | 38 / 39 | 38 / 55 | 37 / 38 | 37 / 38 |
| 4 | 10373 | 812 / 853 | 815 / 864 | 766 / 823 | 760 / 819 |
| 5 | 15239 | 607 / 633 | 603 / 895 | 584 / 610 | 588 / 609 |
| 6 | 465 | 47 / 50 | 49 / 50 | 41 / 43 | 41 / 72 |
| 7 | 1920 | 90 / 93 | 90 / 92 | 90 / 91 | 90 / 93 |
| 8 | 266 | 54 / 55 | 55 / 56 | 44 / 46 | 45 / 46 |
| 9 | 332 | 31 / 32 | 32 / 33 | 34 / 36 | 35 / 36 |
| 10 | 164 | 45 / 46 | 46 / 47 | 39 / 40 | 38 / 41 |
| 11 | 578 | 41 / 42 | 41 / 43 | 38 / 40 | 39 / 40 |
| 12 | 1404 | 111 / 129 | 110 / 131 | 113 / 132 | 220 / 264 ¹ |
| 13 | 345 | 55 / 58 | 54 / 56 | 62 / 64 | 108 / 126 ¹ |
| 14 | 432 | 34 / 35 | 34 / 43 | 33 / 34 | 52 / 72 ¹ |
| 15 | 817 | 112 / 137 | 112 / 138 | 97 / 163 | 96 / 126 |
| 16 | 1188 | 101 / 103 | 101 / 102 | 93 / 95 | 93 / 94 |
| 17 | 1644 | 194 / 516 | 510 / 527 ² | 185 / 354 | 535 / 546 ² |
| 18 | 322 | 53 / 54 | 54 / 55 | 45 / 46 | 45 / 47 |
| 19 | 360 | 48 / 49 | 52 / 53 | 41 / 43 | 42 / 44 |
| 20 | 2362 | 129 / 131 | 131 / 134 | 102 / 131 | 103 / 131 |

¹ Not reproduced on three repeat runs (m12 ≈ 110, m13 ≈ 60, m14 ≈ 33 in all modes): noise.
² Module 17 is bimodal (≈190 or ≈510 ns per process) in every mode; see risks.

Across the 20 modules clang 18 is 3–21 % faster than g++-14 on 14 of them; it is slower on module 9 and level on 7 and 14 (12, 13 and 17 are noise or bimodal). C++20 and C++26 are within noise of each other with either compiler. Since neither compiler offers C++26 library features that affect this code (see §5), **neither standard wins on speed; C++20 stays the default.**

### Large batches (existing grid solver, g++14 C++20, ms)

| n³ | MatrixFree | SparseAuto | IC0 | AMG |
|---|---|---|---|---|
| 8 | 0.19 | 0.17 | 0.16 | 0.49 |
| 16 | 3.69 | 2.38 | 2.33 | 5.77 |
| 32 | 36.7 | 37.7 | 37.1 | 87.2 |
| 48 | 193 | 241 | 216 | 405 |

All solves reach a relative residual below 1e-9. On this CPU AMG is the slowest at every size
(2–2.5×). The solver code is unchanged; choosing which solver to route to is left to the maths owner (ChatGPT).

### Frame impact (120 Hz frame loop doing real AML calls; background = continuous 32³ grid solves; 3 runs × 5 s each, final code)

| Mode | Frame p99 interval (µs) | Hitches >12.5 ms | Background solves / 5 s | Peak RSS |
|---|---|---|---|---|
| none | 8 439–8 467 | 0–1 ¹ | 0 | 3.9–4.0 MB |
| one thread per job (BackgroundJob pattern, 4 in flight) | 12 875–15 895 | 8–14 | 234–263 | 13.4–13.5 MB |
| existing `submit_grid` (single slot) | 8 419–8 453 | 0 | 136–141 | 6.7–6.8 MB |
| kernel, 1 worker | 8 434–8 447 | 0 | 137–139 | 8.1 MB |
| kernel, 2 workers | 8 434–8 471 | 0 | 132–135 | 8.1–8.3 MB |

¹ One hitch in one of the three runs with no background work at all: VM scheduling noise.

Across the five measurement rounds during development, thread-per-job ranged from 6 to 15 hitches per 5 s; the kernel was 0 every time.

One thread per job gets about 1.8× the background throughput, but it takes that from the frame
thread's core and causes visible hitches. The kernel keeps the frame interval the same as with
no background work. On 2 vCPUs the second worker is reserved for frame work, so background
throughput does not rise; on 24 threads it would have 21 background-capable workers
(not measured). No frame computation overran its deadline in any mode. The effect shows up as
late wake-ups, i.e. scheduler contention.

## 5. Languages and C++20 vs C++26

Toolchains: g++ 14.2.0, clang 18.1.3, rustc 1.101.0 (the pin `mtb_precise` requires),
go 1.27.5, Python 3.13.18.

| Mode | `__cplusplus` | Notes |
|---|---|---|
| g++-14 `-std=c++20` | 202002 | |
| g++-14 `-std=c++26` | 202400 | draft/partial: `placeholder_variables` only; no `std::simd`, `std::linalg`, pack indexing |
| clang 18 `-std=c++20` / `-std=c++26` | 202002 / 202400 | draft/partial; same missing features |

C++26 is therefore **partial draft support**. The code builds and passes every test in both
modes. No C++26-only optimisation is available to put behind a feature check with these
compilers, so none was added; this needs revisiting with GCC 15+ or clang 19+.

**Same C++ maths, different callers** (C ABI `lang/hm_capi.cpp`; the caller owns every buffer):

| Caller | Library | Module 9 call (ns) | Shared dd_sum of 1e7 (ms) | Startup (ms, median) |
|---|---|---|---|---|
| C++20 | C++20 / C++26 | 49.4 / 49.2 | 51.3 / 51.4 | 3.99 / 3.97 |
| C++26 | C++20 / C++26 | 47.4 / 48.0 | 50.8 / 51.0 | 3.90 / 3.93 |
| Rust | C++20 / C++26 | 48.1 / 47.2 | 51.0 / 50.7 | 4.14 / 4.18 |
| Go (cgo) | C++20 / C++26 | 84.9 / 81.6 | 51.0 / 51.5 | 5.44 / 5.65 |
| Python (ctypes) | C++20 / C++26 | 1678 / 1691 | 51.2 / 50.9 | 25.6 / 25.8 |

**Independent implementations** (each language's own TwoSum loop over the same 1e7 values, ms):
C++ 18.4–18.8, Rust 18.9–19.0, Go 20.3–20.4, Python 646 per 1e7 (measured on 1e6).

Accuracy is checked against the exact sum (MPFR, 4096 bits, inputs exact). Every C++, Rust and Go
row, and Python's shared-library rows, give bit-identical `hi`/`lo` with relative error 0. Module 9
matches sin/cos to 9.1e-17 relative error. Python's native row sums a different sample (1e6
values), so it is not bit-comparable. The existing `mtb_precise` crate passes its 9 tests against
both the C++20 and C++26 libraries.

**Fastest verified routes:** small real-time calls go direct C++ or Rust over the C ABI
(Go costs about 35 ns more per cgo call; Python ctypes costs about 1.6 µs, so keep Python off the
frame thread). The large 1e7 batch costs the same from every language, because the call overhead
is negligible and the buffer isn't copied. The shared `mtb_dd_sum` (full double-double, 51 ms) is
2.7× slower than a plain TwoSum loop (18 ms). Both are exact on this data set, which is too
easy to separate their accuracy; choosing between them needs a harder data set
(proposed; owned by the maths side). No mandatory chains: every caller reaches C++ in one hop.

**Skipped combinations:** Rust↔Go and Go↔Python directly (no shared interface exists;
each reaches the same C++ in one hop). C++ modules across standards were tested only through the C ABI, not
through C++ ABI linking of mixed-standard object files.

## 6. HM 2.5 extreme precision (offline, 3,010,310 digits)

`precision/extreme_check.py` imports HM 2.5 unchanged and runs each case in its own subprocess
(never on a frame thread) with a timeout. It verifies independently with GMP/MPFR at 10,000,256
bits from exact rational inputs. `meets_2^-10M` uses the MPFR binary exponent
(err = m·2^e, 0.5 ≤ m < 1, so err < 2^e exactly). Exact zero is checked for exact equality.

| Case | log2 rel. error | HM solve (s) | HM Fraction check (s) | MPFR check (s) | Peak RSS |
|---|---|---|---|---|---|
| 1 + 1e-1200 − 1 | exact | 0.0 | 0.9 | 0.3 | 41 MB |
| 1 − 1 + 0 (exact zero) | exact 0 | 0.0 | 0.9 | 0.0 | 27 MB |
| 1/3 | −10 000 040.0 | 0.002 | 187.6 | 0.33 | 52 MB |
| 22/7 | −10 000 041.1 | 0.003 | 188.5 | 0.32 | 52 MB |
| √2 | −10 000 038.2 | 79.4 | 553.7 | 0.81 | 52 MB |
| ‖(2,3,6)‖ = 7 | exact | 54.5 | 6.8 | 0.16 | 50 MB |
| ‖(1,1,1)‖ = √3 | −10 000 038.6 | 57.6 | 528.3 | 0.44 | 52 MB |
| dot, mixed scale | exact | 0.0 | 0.9 | 0.29 | 41 MB |

All 8 cases pass; no timeouts. Timings were taken while other builds shared the 2 vCPUs, so treat
them as upper bounds. **Slow verification:** for the irrational results (1/3, 22/7, √2, √3), HM 2.5's own Python
`Fraction` oracle accounts for 87–99.7 % of the wall time (11 % for the exact ‖(2,3,6)‖). An MPFR check takes under 1 s. An earlier version of this harness
computed log2 at 10M-bit precision and spent about 27 s per case on it; it now uses the
exponent (fixed). Supported here: sum, dot, divide, sqrt, norm3. Not covered:
transcendental functions, matrix4, quaternion, and the C++ AML modules (these are double
precision by design).

## 7. AI infrastructure

The AML adapter (`AmlService`) runs concurrent grid solves within the worker budget (the
existing path allows one), and runs module calls at any priority. Memory admission accepts a
callback, e.g. `UmaMemoryBudget::global().current()`. **Not done here:** MTB AI Master,
workers, A/B/C/D, model loading and unloading, weight sharing and background learning. No models or
weights are present in this public subset, and that work belongs to ChatGPT. No synthetic model
fixtures were created. No weights, learning records or models were touched.

## 8. Independent review and corrections

A separate reviewer rebuilt the branch from GitHub, confirmed the headline claims, and
found 11 defects. I fixed all of them, each with a check in `tests/kernel_regression_test.cpp`:

| # | Defect | Fix |
|---|---|---|
| D1 | stats race on `queue_high_water` | counter guarded by the queue mutex and copied under both locks |
| D2 | `deterministic_reduce` use-after-scope on unwind | functor held by `shared_ptr`; scope guard waits for every chunk |
| D3 | chunk-count overflow (silently did nothing) | `n/grain + (n%grain != 0)`; absurd counts → `Rejected` |
| D4 | memory admission overflow; admitted estimates not counted; nested bypass | saturating CAS over reserved bytes; applied before the inline path |
| D5 | `shutdown()` from a worker left tickets pending (self-join) | resolve queued tickets first; never join self; workers use `try_lock` |
| D6 | worker 0 could be blocked by Interactive work | worker 0 takes FrameCritical only (with ≥ 2 workers) |
| D7 | counters bumped after signalling | bump before `finish()` |
| D8 | nesting detection per thread, not per kernel | `thread_local const Kernel*` |
| D9 | build scripts ignored compile failures | wait on each PID; stale binaries removed |
| D10 | `AmlService` job captured `this` | cache held by `shared_ptr` in the job |
| D11 | `wait_for(max)`, double `take()`, empty ticket, shutdown window, C ABI `last_error`, callers ignoring return codes | each handled; callers check return codes |

The second review (a new reviewer, working from the pushed branch) confirmed that D1–D11 are fixed, and that
every check except D1's fails on the old code. It then found new defects introduced by the fixes:

| # | Defect | Fix | Check |
|---|---|---|---|
| N1 | `shutdown()` from a worker joined a peer that was waiting on it → deadlock | from a worker, shutdown cancels and signals only; non-worker callers and the destructor join | `n1_worker_shutdown_no_deadlock` |
| N2 | A→B→A nesting across kernels deadlocked after D8 | blocking waits on worker threads **help**: a not-yet-started job is claimed and run by the waiter (exactly-once claim) | `n2_cross_kernel_nesting` |
| N3 | with 2 workers, a job waiting on a later job deadlocked after D6 | same help-while-waiting mechanism | `n3_dependency_two_workers` |
| N4 | shutdown comment overstated; `enabled()` stayed true | `enabled()` false as soon as shutdown starts; comment corrected | in N1 check |
| N5 | C ABI kept a stale error on the −2 path | cleared at entry; −2 sets "invalid pointer" | `d11_misc` |
| N6 | chunk cap 2^22 allowed ~800 MB | cap 2^16 (~20 MB of job records) | `n6_chunk_cap` |
| N7 | reservation leak if enqueue throws (by reading) | enqueue failure drops the job and releases | by reading |
| N8 | NaN `wait_for` | NaN behaves as `wait()` | by reading |
| D1 check | did not catch the old race | rewritten on the reviewer's pattern (TSan flags the old code 3/3) | `d1_stats_race` |
| D9 check | not automated | `run_checks.sh` requires the C++17 build to fail | `run_checks.sh` |

The round-1 D1 check could not fail against the round-2 header, because that race was already fixed there;
it does fail against the original code (34435a7).

**Round 3** (a third reviewer, reviewing help-while-waiting):

| # | Defect | Fix | Check (fails on the round-2 header?) |
|---|---|---|---|
| R1 HIGH | a job helped on kernel A's worker used kernel B after B was destroyed (use-after-free) | job accounting moved to a shared `Core`; jobs never touch the `Kernel` | `r1_helped_job_outlives_kernel` (ASan heap-use-after-free: yes) |
| R2 MED | unbounded help recursion: stack overflow at a 100k-deep chain | help depth capped (now 512, see round 4); deeper chains can block | `r2_deep_chain` is a guard only (3000 deep); it cannot fail on the old code without a hang |
| R3 MED | `wait_for` ignored its timeout on workers | `wait_for` never helps | `r3_wait_for_timeout_on_worker` (yes) |
| R4 MED | two kernels shutting each other down from workers deadlocked (pre-existing) | no worker of any kernel joins in `shutdown()` | `r4_cross_shutdown` (yes: hangs) |
| R5 LOW | helped jobs stayed queued and caused spurious Reject | claimed jobs purged before the capacity check | `r5_no_stale_capacity` (yes) |
| R6 LOW | job captures destroyed after the waiter woke | captures destroyed before `finish()` | `r6_captures_before_signal` (yes, after fixing the check itself: its first version copied the capture, so it could not fail) |
| R7 design | helping ignores lanes | documented: only a worker that is already blocked helps, and it runs only the job it waits on | — |

**Round 4** (a fourth reviewer, reviewing the round-3 fixes; its 2000-iteration stress of two kernels with random
cross-kernel waits, shutdowns and destruction order was clean under ASan and TSan, with exact accounting):

| # | Defect | Fix | Check (fails on the round-3 header?) |
|---|---|---|---|
| Q1 MED | the purge destroyed helped jobs' results while holding the kernel lock: a result whose destructor calls back into the kernel deadlocked | purged jobs moved out and destroyed after unlocking | `q1_purge_outside_lock` (yes: hangs) |
| Q2 LOW | a callable that throws while being moved after admission left the job unaccounted and leaked its reservation (pre-existing) | job marked Failed, reservation released, exception rethrown | `q2_throwing_callable` (yes) |
| Q3 LOW | O(n) purge under the lock on every submit to a full lane (43 µs at 16k) | purge only if some job was helped since the last purge; `Stats::purges` | `q3_no_needless_purge` (cannot compile against the old header: new counter) |
| Q4 MED | the 4096 help-depth cap counted nesting, not stack bytes; a 4000-deep chain of 2 KB jobs overflowed | cap lowered to 512 (~16 KB of stack per level on 8 MB stacks); comment corrected | `r2_deep_chain` asserts observed depth ≤ 512 |
| — | `enabled()` could briefly stay true when a worker's shutdown returned early; error-string `bad_alloc` could escape `run()` (both by reading) | `closing_` flag set first; error assignment cannot throw | by reading |
| Q5 limit | destroying kernel B from kernel A's worker joins B's threads and can deadlock if a B worker waits on that A job | documented: destroy kernels from a non-worker thread | — |

My own mistake in this round: I first raised `r2_deep_chain` to 900 jobs, assuming two workers could
help up to 2 × 512. It hung, because both workers had started before the chain was released, so only one could help.
The supported depth is therefore `max_help_depth`, not `max_help_depth × workers`; the test and comments now say so.

**Round 5** (a fifth reviewer, reviewing the round-4 fixes; 2000-iteration cross-kernel stress clean under ASan and TSan):

| # | Defect | Fix | Check (fails on the round-4 header?) |
|---|---|---|---|
| S1 MED | the helped counter moved only after a helped job finished, so its stale entry made the lane look full for the job's whole run (spurious Reject) | counted when the helper claims the job | `s1_helped_counted_at_claim` (yes) |
| S2 LOW | an allocation failure in the purge left the job unaccounted and leaked its reservation | reserve inside try/catch before anything moves; drop the job on failure | `kernel_oom_test` (yes: 1/3 on the old header) |

The first version of `kernel_oom_test` replaced only some forms of `operator new`, and ASan flagged the
resulting mismatch; all forms are now replaced. The round-5 fixes were verified by these checks failing on the old
code and by the full gate, but **not by a further independent review**.

**Known limits (not fixed):** dependency chains deeper than `max_help_depth` (512) can block. Destroying a kernel from
one of its own workers is unsupported. Destroying it from another kernel's worker joins from that worker,
and can block if a peer waits on that worker (destroy kernels from a non-worker thread). A cycle of jobs that are *already running* and wait on each other still deadlocks
(helping can only claim jobs that have not started).

Against the round-1 header, the new regression test deadlocks and is killed by the timeout (`run_checks.sh` counts that as a failure); against the final header it passes.
Non-worker threads, such as the frame thread, never run other jobs while waiting. Only worker threads help, so a
FrameCritical job that blocks on a Background ticket may run that Background job on worker 0; that is the caller's choice.

Also found while benchmarking, and guarded against: the Rust native loop had been hoisted out of
the timing loop (it read 0 ms). `accuracy.py` now fails any non-positive timing.

## 9. Conflicts and boundaries

* Checkpoint 45's `game_ai_live.hpp`: not touched.
* The checkpoint 42 sparse solver candidate: not reapplied or promoted.
* HM 2.5, AML V10, the router, the Rust crate, models, weights, training records: unchanged.
* Proposed change for the HM owner (**not made**): verify HM 2.5 results with GMP integers or
  MPFR instead of Python `Fraction`, which would cut √2 verification at 3M digits from about 554 s to under 1 s.

## 10. Hardware tests still needed (HX 470 PC)

1. Windows 11: MSVC build of the kernel headers and tests (C++20 and `/std:c++latest`).
2. `frame_impact_bench` with 22 workers on 24 threads, alongside real render, physics, audio and input threads.
3. UMA pressure: run memory admission against `UmaMemoryBudget` and the Radeon 890M's shared memory.
4. DX12, Vulkan and HIP paths (none exercised here); XDNA 2 NPU detection (capability-based only).
5. Module 17 bimodality on Zen 5; clang vs MSVC vs GCC codegen.
6. Power and thermals during sustained background load.

## 11. Integration instructions for ChatGPT

1. Include `MASTER/kernel/include`; create one `mtb::kernel::Kernel` per process from
   `Config::from_environment()`. With the flag unset nothing changes.
2. Route background grid solves through `AmlService::grid(..., Priority::Background)` in place of
   `math10::submit_grid` where more than one may be in flight. Keep `submit_grid` as the fallback.
3. Submit per-frame maths as `Priority::FrameCritical` with a deadline, and AI/batch work as
   `Background` with a `memory_estimate` and `memory_in_use = []{ return UmaMemoryBudget::global().current(); }`.
4. Foreign languages link `libmtb_hm.so` (built by `lang/build_libs.sh`) through `hm_capi.cpp`; the caller owns all buffers.
5. Run `bash MASTER/kernel/run_checks.sh` in CI before enabling the flag by default.
6. Rollback: unset `MTB_ADAPTIVE_KERNEL`, or revert the branch (changes are confined to `MASTER/kernel/`).

## 12. Kernel 1.1 (1 Jan 2027 work order, Part A)

Base for this batch `99fbefde` → head in the PR. Cloud VM as above (Xeon 2 vCPU, g++ 14.2, clang 18.1.3). Unique checks per configuration: kernel_test 159, kernel_regression_test 58, kernel_oom_test 3, **kernel_deps_test 80 (new), kernel_deps_oom_test 3 (new)** = 303, plus 8 review reproducers in their own processes, each run on g++-14 and clang 18 in C++20 and C++26, under TSan and under ASan/UBSan. Plus 30 isolated-process dependency-chain runs with a watchdog. The C++17 build must fail. One command: `bash MASTER/kernel/run_checks.sh`.

History of the depth numbers, resolved against source: the help cap went 256 → 4096 → 512 and the sync-chain test went 3000 → 900 (hung) → 500. In 1.1 the cap stays 512 as a nesting bound only; stack safety is now measured in bytes; deep chains use `submit_after`.

**A1 Deep dependencies.** Reproduced first, in isolated processes under a watchdog, on 99fbefde:

| Case (both workers occupied, one can help) | 99fbefde | 1.1 sync `wait()` | 1.1 `submit_after` |
|---|---|---|---|
| 511 / 512 / 513 jobs, 1 or 2 workers | completes (nesting 509–512) | completes | completes (nesting 0) |
| 900 / 3000 jobs | **blocks forever** (watchdog 124) | ends with a recoverable error (rc 3): `WaitRefused` → the waiting job Failed → its dependants Failed; jobs that ran keep their values | completes |
| 100 000 jobs | — | recoverable error (about 21 s with the 200 ms grace) | completes in 152–212 ms |
| 256 KB stacks, 4 KB per job, 60 jobs | **crash** (SIGSEGV, 139) | recoverable error | completes |
| 256 KB stacks, 30 / 40 jobs | 30 completes | completes | completes |

What changed: `submit_after(deps, …)` queues a job only when every dependency has finished. No thread waits, release runs through a per-thread trampoline (no recursion), and a failed or cancelled dependency makes the dependant Failed without running. Cycles cannot be expressed. A synchronous `wait()` returns `Status::WaitRefused` instead of blocking where blocking could never finish: the job is unstarted, this worker may not help (nesting 512, or stack below a quarter of the thread's stack, 32–128 KB), and nobody claims the job within 200 ms; or a wait-for graph finds a cycle. Waits on worker threads block in 1 ms slices and keep helping, so a job released later is picked up. A waiting worker helps an unreleased job's dependencies, never the job itself.

**A2 Lifetime.** 99fbefde: destroying a kernel from its own worker, or from another kernel's worker while a peer waits back, aborted with `Resource deadlock avoided`. 1.1: worker state lives in a shared object owned by the workers, and `~Kernel` on any worker hands the threads to a reaper thread (a process-lifetime object, never a worker). Both cases complete. Checked too: repeated and simultaneous shutdown, throwing jobs, queued cancellation, both destruction orders with cross-kernel dependants, every ticket resolving, reservations back to 0, and thread count back to baseline + 1 (the reaper).

**A3 Independent review of the final code.** The round-5 items on 6855d8e passed: a full lane while a helper runs, purge allocation failure, re-entrant destructors, FIFO after a purge, exact accounting, and lock order. The reviewer then found six defects in 1.1. All are fixed, each with a check:

| # | Defect | Fix | Check |
|---|---|---|---|
| C1 CRITICAL | waiting on a `submit_after` job ran it before its dependency finished | release gate; helpers run the dependencies, never an unreleased job | `a3_wait_does_not_run_unreleased` |
| H1 HIGH | disabled kernel: a released job waiting on a new `submit_after` ticket deadlocked (trampoline deferral) | `wait()` drains the thread's own deferred callbacks first | `a3_disabled_nested_after` |
| M1 | allocation failure in `submit_after` or release lost jobs and broke accounting | exception-safe registration and release | `kernel_deps_oom_test` (60-point sweep: 0 lost) |
| M2 | fixed 128 KB margin refused a 30-job chain that 99fbefde completed on 256 KB stacks | margin = a quarter of the stack (32–128 KB); wait if a peer worker is free | probe: 30 and 40 must complete |
| L1 | stack guard ignored the caller's frame | measured in a non-inlined function | `a3_stack_guard_counts_frame` (its first version was defeated by clang shrinking a constant alloca) |
| L2 | disabled kernel after shutdown ran dependants instead of cancelling them | closed state checked for every kernel | in `a3_disabled_nested_after` |
| — | static destruction order (wait graph vs reaper) at exit | both are process-lifetime objects | by reasoning |

**Final review of 8bd89a0** (a separate reviewer): the release gate held under race stress; the OOM sweep, drain and earlier patterns passed. It found 6 further defects, 5 of them reproduced. All are fixed, and the reviewer's reproducers now run in `run_checks.sh` from `tests/review/`:

| # | Defect | Fix | Check |
|---|---|---|---|
| D1 HIGH | wait cycle through an unreleased dependant not detected → two workers deadlocked (introduced by C1) | the wait-for graph follows an unreleased job's pending dependencies; per-thread stack of nested waits | `review/r1_cycle_unreleased` (refused, no hang) |
| D2 | the error-string allocation in `drop()` could throw after the claim → job lost under OOM | `set_error(const char*) noexcept`, string built inside the guard | `review/r9_oom` (1108 tickets: 0 lost, 0 bad accounting) |
| D3 | `wait_for` on a disabled kernel inside a callback timed out (deferred release never ran) | `wait_for` drains this thread's deferred callbacks | `review/r3_waitfor_disabled` |
| D4 | `dependency_failed` bumped after waiters woke (caused one `run_checks` failure) | extra counter bumped inside `drop()` before `finish()` | `a4_dependency_failed_counted_before_wake`, `review/r6` (0/20000 stale) |
| D5 / D6 | "free worker" estimate double-counted the waiter (false refusal) or counted a worker that never frees up (permanent block) | estimate removed: at the help limit a waiter keeps helping for up to 200 ms (`limited_wait_grace`), then refuses recoverably | `review/r2_doublecount` (peer free after 100 ms: ok), `review/r5_falsefree` (refused, no hang) |
| — | nested drains recursed without bound (crash at 10 000) | drains count toward the 512 nesting limit; past it, a wait on work only this thread could run is refused | `review/r8_drain_depth` (10 000: recoverable; flat 100 000 chain: ok) |

Remaining by design and documented: polling `status()` from inside a trampoline callback does not run deferred work (use `wait()`/`wait_for()`). Synchronous nesting beyond 512 ends in `WaitRefused`; use `submit_after`. Worker waits poll every 1–8 ms (the reviewer measured about 4 % of one core for 16 blocked workers at 1 ms). **This last set of fixes has not had a further independent review (pending).**

**A4 Performance (synthetic 120 Hz loop, 3 × 5 s, final code).** A hitch is a frame interval over 12.5 ms.

| Mode | Frame p50 / p95 / p99 / worst (ms) | Hitches | Solves / 5 s | Peak RSS (MB) |
|---|---|---|---|---|
| none | 8.33 / 8.39–8.40 / 8.42–8.44 / 8.51–8.78 | 0 | 0 | 3.9–4.0 |
| one thread per job | 8.33 / 12.08–12.25 / 15.70–15.92 / 17.26–20.42 | 17–23 | 420–435 | 13.3–13.4 |
| existing `submit_grid` | 8.33 / 8.37–8.38 / 8.40–8.43 / 8.90–9.36 | 0 | 220–235 | 6.7–7.1 |
| kernel, 1 worker | 8.33 / 8.36–8.37 / 8.41–8.47 / 8.94–12.36 | 0 | 229–239 | 8.1–8.2 |
| kernel, 2 workers (worker 0 frame-only) | 8.33 / 8.36–8.38 / 8.41–8.44 / 8.63–8.96 | 0 | 236–239 | 8.0–8.2 |
| kernel, 2 workers, unprotected | 8.33 / 8.34 / 8.36–8.41 / 12.02–12.26 | 0 | 451–465 | 10.3–10.6 |
| `MTB_ADAPTIVE_KERNEL` unset | as existing | 0 | 234–236 | 7.8–8.0 (kernel disabled) |
| `MTB_ADAPTIVE_KERNEL=1` | as kernel, 1 worker | 0 | 231–239 | 8.1–8.2 (enabled) |

Throughput trade-off, investigated: on 2 vCPUs the frame-only worker 0 halves background throughput. An unprotected two-worker kernel matches thread-per-job throughput with no hitches, because two workers do not oversubscribe the way four threads do. Its worst frame is 12.0–12.3 ms, near the hitch threshold. On 24 threads the reserved worker costs 1/22 of the budget. The default stays protected; choosing unprotected on low-core machines is left to the integrator, not decided from one host. Backlog stays at the producer's limit of 4 in every mode, and background work never starved. These results are synthetic, not from real games.

**Interface changes for ChatGPT.** New: `submit_after(std::vector<Dependency>, Priority, F, Options)`, `Ticket::dependency()`, `Status::WaitRefused`, `Stats::dependency_failed`, `Stats::waits_refused`. Behaviour change: `Ticket::wait()` can return `WaitRefused`, and `get()`/`take()` then throw. Existing callers that only compare with `Ok` are unaffected. The flag, rollback (unset `MTB_ADAPTIVE_KERNEL`) and the legacy `submit_grid` path are unchanged. Windows `GetCurrentThreadStackLimits` is used but unbuilt here (unverified).
