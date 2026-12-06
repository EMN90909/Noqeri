# Leash Security Model, Edge Cases, and Swarm Scaling Guide

## 1. What Leash Actually Locks Down

Leash enforces memory safety primarily at compile time (`LeashVerifier`, `LexicalLoanChecker`, and `SendSyncChecker`) paired with disciplined arena lifecycles (`Runtime/native/leash_runtime.cpp`):

- **Non-Lexical Borrow & Lifetime Tracking:** `LexicalLoanChecker` (`Include/noqeri/loan_checker.hpp`) tracks borrows up to their **last actual use** rather than holding locks until the end of a lexical block, preventing dangling pointers to freed or out-of-scope values while keeping code ergonomic.
- **XOR Aliasing (Read vs. Write Exclusivity):** Enforces exclusive mutable access or shared immutable access—so two paths cannot mutate the same memory concurrently or alias a buffer while another path invalidates or resizes it.
- **Thread-Escape Checks:** `SendSyncChecker` catches references or non-sendable state escaping across threads before data races happen, which is critical as `Swarm` worker scheduling (`Tide`) scales across cores.
- **Arena Reset Safety & Checked Provenance:** Inline arenas (`nq_leash_arena`) and NIR stack-provenance tracking (`LeashVerifier::validate` in `Compiler/toolchain.cpp`) verify that references tied to an arena or function-local storage cannot outlive an arena reset or escape into unverified address space.
- **By-Value vs. Reference Returns (Fixed in `fb4f866`):** Checking `fn.resultType.kind` before flagging `NQR-L5402` lets functions return owned by-value records (such as `ChecksumFrame`) cleanly while still blocking escaping stack pointers or borrowed slices.

---

## 2. Security Guarantees & Real Edge Cases

Leash eliminates spatial and temporal memory bugs in safe Noqeri code (removing whole classes of buffer overflows, use-after-free bugs, and data races), **but no compile-time borrow checker is a silver bullet for every threat**:

1. **`unsafe` / FFI / Raw Pointers & `InlineAsm`:** Any code dropping into raw pointers (`*T`, `*volatile T`), C FFI (`extern`), or `NirOp::InlineAsm` steps outside Leash's static proof boundary. Treat those blocks as a small, audited trust boundary—validate lengths, bounds, and lifetimes before crossing into raw C or assembly.
2. **Integer Overflow & Arithmetic Wraparound:** Memory safety is not arithmetic safety. Unchecked index math or size calculations passed into allocations or slices can still wrap or underflow if bounds are not checked—especially on untrusted inputs like external network payloads or large CSV/TSV/NQSV files.
3. **Logic Bugs, Injection & Deserialization:** Leash stops memory corruption, not SQL/command injection, path traversal, auth flaws, or malformed input parsing. Input validation (`nodule_pack.cpp` path-traversal rejection, `noqerisql` parameterized query policies, strict parser limits) sits at the application and parser layer.
4. **Compiler & Optimizer Soundness:** The `fb4f866` fix to `!alias.scope` / `!noalias` metadata in `Include/noqeri/direct_llvm.hpp` illustrates why compiler passes need strict tests: malformed or speculative alias metadata can trick LLVM into reordering or eliding a load/store across an alias boundary. Keeping `LeashVerifier`, `DirectLlvm`, and backend tests tight protects soundness as `Swarm` passes grow.

---

## 3. Keeping Security Tight While Scaling Swarm & Parsers

- **Keep `unsafe` / FFI tiny and wrapped:** Expose safe Noqeri APIs over any C/LLVM/SIMD/arena internals so callers get Leash guarantees by default. When using `swarm.dispatch` / `nq_swarm_dispatch` or `extern` FFI, wrap *only* the raw dispatch call in `unsafe { ... }` so surrounding task/worker setup remains checked by `SendSyncChecker` and `LeashVerifier`.
- **Bound untrusted inputs early:** Enforce max record/row/line/allocation sizes when parsing external formats (NQSV, NQON, `.ndl` archives, network payloads) so crafted inputs cannot trigger runaway memory growth or integer wraparound.
- **Test edge cases alongside happy paths:** Pair every new Leash or `Swarm` rule with negative tests verifying that bad aliases, escapes, zero-sized allocations, and arena resets still fail closed.

---

## 4. Swarm, Etch<T>, Leash & Loom Scaling Notes (Compute & Bandwidth)

| Workload | Where Leash / Swarm / Etch\<T\> / Loom Help |
| --- | --- |
| **Matrix (`256×256` & larger)** | Cache-blocked/tiled `i-k-j` / GEMM loops keep working sets in L1/L2; `Weave` (loop fusion/interleaving) and `Anchor` (aligned, cache-friendly layouts) shine when moving beyond `256×256` where cache misses and memory bandwidth dominate. |
| **Sorting (`2k` and larger)** | For structured/custom-key or frequent-alloc sorts, `Leash` arenas avoid per-element heap churn, while `Gaze` / `Tide` partition and filter chunked data without copying whole structures unnecessarily. |
| **Image (`512×512` & multi-pass pipelines)** | Single-pass `512×512` runs in `0.0014 s` (`LLVM AOT`); on multi-pass pipelines (blur/resize/color/filter), `Weave` pass fusion keeps pixels hot in L1/L2 instead of round-tripping intermediate buffers to DRAM. |
| **Memory Bandwidth** | Real slowdowns on larger datasets come from DRAM bandwidth and cache misses rather than raw ALU ops. `Gaze` (skipping cold work), `Weave` (fusing passes), `Tide` (pacing worker/IO flow), and `Anchor` (contiguous layouts without pointer chasing) target bandwidth limits directly. |

> **Benchmark Timing Note (`build-exe` vs. `median_gate.py`):**
> Standalone `build-exe` Sorting measured `0.000887–0.000973 s` via `harness_rss` (`vfork` + `execvp` + `wait4`), which includes ~0.3 ms of OS process spawn/exit overhead, whereas `median_gate.py` (`0.000586 s`) measures only the internal `noqeri_entry` execution window via `harness_timed.c`.

## 5. Local closure capture loans (qualification candidate)

Copy scalar snapshots are independent of their original storage. A named closure may also capture a const shared reference to a local numeric/bool scalar through direct dereference. Leash validates a single direct origin, excludes other address exposure and first-class reference uses, and keeps a shared loan pinned through the lexical closure scope even when the source reference has no later textual read. Rebinding the owner during that scope fails; mutation after scope exit is permitted. No dynamic closure escape or general `&mut` capture is admitted. Known overlapping map/filter storage roots fail before lowering. A runtime byte-range guard rejects overlapping external slices before the first callback or store; named destinations require []mut T or .mut_borrow(), while direct slice(writableArray) remains compatible. This restricted proof is not a claim of complete reference, arena or thread ownership soundness.
