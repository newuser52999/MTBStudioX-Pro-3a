# Kernel work

Branch from r13/cp44-kernel into claude/adaptive-kernel-r13-cp44. Run the README baseline first. The seven changes through checkpoint 44 are already applied. Keep the checkpoint 42 sparse solver candidate isolated pending reconciliation. Leave models, weights, training records and unrelated subsystems unchanged.

Trace scheduling, buffer ownership and the HM 2.5 router under MASTER/source/packages/hybrid_intelligence and MASTER/source/MTB_AI_5/MASTER280/Source/WindowsNext. Measure small calls and large batches. Prototype a shared worker budget, bounded queues, frame priority, cancellation and deterministic fallback behind an opt-in flag. Preserve C++20 compatibility. Test C++26, Rust and Go where available. Keep Python scientific tasks off the frame thread. Evaluate relative error below 2^-10000000 only for appropriate offline operations with independent checks and exact zero handling.

Report commands, median and p95 latency, peak memory, numerical error, failure recovery, frame impact, unsupported targets and rollback steps. Use a draft PR only. No merges, main edits, private data, credentials or PC access.
