# Compiler hardening phase 2

The bootstrap compiler now tracks slice-view loans by binding identity rather than name.
It merges possible loan origins at conditional and short-circuit joins, computes a
conservative fixed point on loops, and retains break/continue paths. Nested shadowing
does not cancel outer loans. Direct writes to owners and overlapping views are rejected.
The analysis is lexical/conservative; it does not prove disjoint subranges, raw pointer
provenance, returned borrows, interprocedural mutation or full nonlexical ownership.

Structural Send/Sync eligibility is exposed through SendSyncChecker::infer. Plain numeric
and boolean values, fixed arrays of eligible elements, and records of eligible fields
are classified recursively. Pointers, slices, strings, lists, unresolved and recursive
types fail closed. This is not a typed thread-transfer ABI: the current thread API passes
integer entry/context addresses. In --safe mode those raw entry points and detach calls
require explicit unsafe blocks; ordinary functions whose names happen to contain thread
or spawn no longer trigger the previous name heuristic. Legacy --unsafe/default mode
remains permissive for compatibility.

The strict safety pass now consumes type-checker annotations for raw indexing, raw
pointer conversions and pointer-backed slice construction. Top-level statements, FFI,
untyped host/ABI calls, inline assembly, intrinsics and raw atomic memory operations
are checked. Strict mode does not yet prove all memory safety. No new source syntax.

Qualification: loan_flow and thread_traits standalone tests passed with Clang at -O0
and -O3 with ASan/UBSan. The AST loan checker test passed with the same flags using
the repository's AST/type/diagnostic interfaces and a small test-only diagnostic
implementation. The real compiler/ABI link, parser integration, full test suite,
Stage-2 parity and performance were not run because the environment could not clone
GitHub (DNS unavailable). CTest targets and additional compiler regressions are
included for qualification on a complete checkout.

Remaining: full Leash move/destructor lowering, lifetime-safe typed thread spawn/join,
interprocedural borrow effects, Mini-Miri provenance, direct LLVM IR, CUDA and .stash
static resolution. The toolchain capability command now describes current limits.
