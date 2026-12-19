# Noqeri syntax and runtime implementation status — v0.1.5.7

**Last source review: 2026-12-19 | Branch: main | Version: 0.1.5.7 (development/SDK metadata).**

Noqeri is a statically typed, general-purpose systems and application programming language with inferred locals, generic functions and records, checked collections, explicit ownership and borrowing, native compilation, C interoperability and WebAssembly support. The hosted compiler is C++17-bootstrapped, with Noqeri-authored compiler components and reproducible NQRI bytecode bootstrap stages.

## Current implementation at a glance

The following reflects current source and documented qualification, not a fresh execution of every test. Source implementation, historical passing tests, and release-wide qualification are distinct.

| Feature | Current status and boundary |
| --- | --- |
| Variables, functions, records, generics, modules | Implemented in hosted compiler; inferred locals, typed expression bodies, private literal-callsite inference, generic specialization and quoted imports. |
| Control flow | `if`, `while`, `repeat`, `loop`, array/slice and selected list iteration, range loops, break/continue, defer and conditional expressions; Stage-2 parity is feature-specific. |
| Grammar 1.5 | Hosted support includes `fn`, `struct`, `:=`, array repeat literals, mutable references, comprehensions, bitwise operators and layout/effect attributes. |
| Owned collections | Scalar numeric/bool growable lists, contextual literals, indexing, mutation and iteration. Current type checker additionally implements explicit local `.move()`, `.clone()` and `.drop()` with moved-value diagnostics. Arbitrary nested elements, escaping owners and universal backend parity are not established. |
| String interpolation | Implemented hosted `f"Hello {name}"` syntax; current parser accepts complete scalar expressions inside placeholders, including arithmetic and indexed expressions, not only simple names. Ordinary strings remain literal. |
| Lambdas and closures | Bounded `map_into` / `filter_into` callbacks and locally bound single-argument expression closures inside functions, with inferred concrete signatures and inline calls. Escaping first-class closures and general indirect calling remain unsupported. |
| Anonymous records | Hosted inferred local scalar-field records; nested/escaping aggregate forms and Stage-2 parity remain limited. |
| Error handling | Integer `throw`, `try`, postfix `?`, borrowed typed Result/Outcome carriers, and pointer `??`; general by-value unwinding and optional chaining are not established. |
| Leash ownership | Compile-time borrow/alias checking, inferred shared slices, last-use loan expiry, explicit unsafe boundaries and moved-value diagnostics. Full ownership and concurrency proof coverage is not claimed. |
| Etch generics | Monomorphization and ISA-specialized symbols; no generic runtime dispatch for qualified instances. |
| Systems and FFI | Fixed-width integers, pointers, volatile memory, atomics, intrinsics, constrained assembly, C ABI and external library linking. |
| Native compilation | LLVM AOT/Loom executable pipeline, portable C11 compatibility backend, direct scalar LLVM lowering and direct native optimization work. Target support and execution qualification differ. |
| WebAssembly | Typed-NIR WASM backend present and registered WASM smoke test; not universal language parity. |
| Self-hosting | Reproducible Stage-2/Stage-3 NQRI bytecode bootstrap has historical passing evidence. Native self-host reproducibility test exists; current release-wide native machine-code self-host qualification is not established by this review. |
| SDK and tooling | v0.1.5.7 metadata, compiler/CLI, NQRI runtime, standard library, package tools, diagnostics, formatter, LSP, native MCP and remote build command. Live remote service availability and distributed SDK artifacts are separate gates. |

### Examples of current hosted syntax

```noqeri
function double(x: int): int = x * 2
let numbers = [5, 10]
numbers.append(15)
for number in numbers {
    print(f"value={double(number)}")
}
```

```noqeri
function example(): int {
    let bias = 3
    let add = |x| x + bias
    return add(4)
}
```

## Current source and verification references

- [Changelog](../CHANGELOG.md) — v0.1.5.7 SDK/MCP/cloud-build alignment and v0.1.5.6 hosted compiler and FFI changes.
- [Parser](../Compiler/bootstrap/parser_host.cpp) and [type checker](../Compiler/type_checker.cpp) — current interpolation, local closures and owned-list semantics.
- [Build and test registration](../CMakeLists.txt) — hosted compiler, native owned collections, Leash, Send/Sync, grammar 1.5, native selfhost reproducibility and WASM smoke tests.
- [Language reference](LANGUAGE_REFERENCE.md), [toolchain contract](TOOLCHAIN_PRODUCTION.md), [production readiness](PRODUCTION_READINESS.md) and [SDK](SDK.md).

The README and older reference sections may retain earlier preview wording. Where historical statements below differ from the current source summary above, the current summary takes precedence for implementation status; historical CI links remain evidence only for their original tested revisions.

## Historical qualification record (through November 2026)

**Historical evidence date:** 2026-11-01 (prior cross-backend evidence retained). This is an implementation and execution
qualification record, not a product roadmap or a claim of full release
fitness. Every advertised language feature must pass all active compiler
stages and supported backends before being considered generally available.

| Requested work | Verified status | Evidence and limits |
| --- | --- | --- |
| Fix Stage-0 interpreter record/array corruption | **Fixed and ASan-tested** | [Memory CI](https://github.com/EMN90909/Noqeri/actions/runs/40367812816). Record/array address-of now uses aggregate backing storage. |
| Stage-1/Stage-2/Stage-3 reproducible NQRI compiler | **Passed** | [Cross-compiler byte equality](https://github.com/EMN90909/Noqeri/actions/runs/40370068449); trusted Stage-1 pinned with SHA-256 `87575227208576182bcf329ad78340e62e21cda38f74eed63863f3200e40bde2`. This is portable **bytecode** selfhosting through the C++ NQRI VM, not native executable selfhosting. |
| Stage-2 executable parity for `repeat`, array/slice `for-in`, typed expression-bodied functions | **Passed representative execution** | [Stage-2 NQRI execution](https://github.com/EMN90909/Noqeri/actions/runs/40371256165). An extended [three-backend differential run](https://github.com/EMN90909/Noqeri/actions/runs/40381230860) compares nested loops, break/continue and arrays; a [seeded 20-program corpus](https://github.com/EMN90909/Noqeri/actions/runs/40401405838) adds varied arithmetic, arrays, conditional flow and nested loops across Stage-0 and rebuilt Stage-2, with three native-AOT samples. Does not imply universal semantic or native-selfhost parity. |
| Private function **parameter and return** type inference | **Partial: qualified scalar literal-callsite inference** | Private unannotated parameters with consistent direct `int`, `float`, `bool` or `string` literal evidence infer exact static types in both compilers; Stage-0, rebuilt Stage-2 NQRI and native AOT agree. Negative tests reject conflicting, missing, and public evidence. [Differential CI](https://github.com/EMN90909/Noqeri/actions/runs/40400201218). General contextual/recursive inference, closures and generic type-parameter inference remain unimplemented. |
| Inferred shared borrows and non-lexical diagnostics | **Stage-0 and portable C11 verified** | A fixed `[T; N]` can pass directly to a `[]T` read parameter; typed NIR inserts the pointer/length view, while `.borrow()`/`.mut_borrow()` are explicit slice disambiguators. Last-use loan expiry permits mutation after the final read, and rejected writes identify the last-read line with clone/copy, arena and by-value repair hints. `noqeri test --checked` keeps allocation identity only in the checked interpreter; release AOT has no borrow table/refcount state. Full Rust-equivalent mutable parameter effects and complete move analysis remain unimplemented. |
| Alias-scope, arena-reset and aggregate-copy hardening | **Compiler-negative and emitter tests verified; Clang/LLD gate capability-gated** | Overlapping views retain one loan root even at different offsets; arena `reset`/`rewind` is rejected while a view can survive a branch, loop or captured closure; aggregate/list/slice/pointer `.clone()`/`.copy()` fails closed until deep ownership lowering exists. Direct LLVM metadata is limited to independent scalar slots. Duplicate Etch bodies deduplicate, conflicts reject, host ISA mismatches fail closed, and ThinLTO cache keys include compiler/toolchain settings. Actual LLVM/LLD execution runs automatically when those tools are installed. |
| Allocator-owned growable `list<T>` literals | **Partial: verified scalar `list<int>`, `list<float>` and `list<bool>`** | Direct local `let numbers = [5, 10]; numbers.push(15)` and context-driven empty `[]` support growable storage, `.size()`/`.length()`, bounds-checked indexing, `.remove_last()`/`.clear()`, and `for item in numbers`. The lowercase `list<T>` annotation is now accepted for scalar owned lists; uppercase `List<T>` remains the caller-owned `std/list` descriptor. Generic element ownership, escaping ownership and fully generalized all-exit cleanup remain incomplete. |
| Anonymous record literals with inferred named fields | **Stage-0 verified; Stage-2 missing** | Inferred local `{id: 3, active: true}` scalar fields now have checked layout and stack-backed NIR storage, with native/reference O0/O3 fixtures ([CI](https://github.com/EMN90909/Noqeri/actions/runs/41284315127)). Duplicate, nested aggregate and escaping-by-value forms are rejected. The self-hosted Stage-2 parser/NQRI and cross-backend ABI are **not implemented** for this syntax. |
| Typed `f"Hello {name}"` interpolation | **Stage-0 verified; Stage-2 missing** | Opt-in scalar placeholders and escaped doubled braces compile to bounded native/interpreter formatting helpers; ordinary JSON/CSS strings remain unchanged. UTF-8 bytes are preserved; native/reference O0/O3 fixtures passed ([CI](https://github.com/EMN90909/Noqeri/actions/runs/41284315127)). Stage-2/NQRI and freestanding parity remain outstanding. |
| Lambda-based `map` and `filter` | **Bounded Stage-0 verified; full closures missing** | Bounded non-escaping expression lambdas `|x| expr` with lexical scalar captures now lower inside `map_into(slice, outputSlice, lambda)` and `filter_into(...)` for numeric/bool scalar collections. These built-ins return written counts and preserve checked destination bounds; native/reference O0/O3 fixtures passed ([CI](https://github.com/EMN90909/Noqeri/actions/runs/41284315127)). First-class closures, function-pointer calling, generators, Stage-2 semantics, and arbitrary `map`/`filter` dispatch remain unimplemented. |
| `?.`, `??`, typed `Result<T,E>` `?` propagation | **Partial: pointer `??`, verified integer-status postfix `?`, typed native Outcomes** | Pointer `??` passes Stage-0/Stage-2/native differential tests. `std/native_outcome` wraps file/fs, HTTP, JSON, NoeSQL transaction and native AI services in `Outcome<T>` with error code/domain/message and explicit cross-type propagation; aggregate string-field runtime tested. Postfix `?` now executes as typed integer-status `try` in Stage-0, rebuilt Stage-2 NQRI and native AOT; negative bool/global tests reject invalid propagation. [Postfix CI](https://github.com/EMN90909/Noqeri/actions/runs/40401036299). 2026-11-01: `TypedResult<T,E>` adds matching-pointer postfix `?` and explicit cross-value-type error propagation preserving `E`; negative mismatched-error-type checking and Linux x86-64 native/reference runs at `-O0` and `-O3` passed [CI](https://github.com/EMN90909/Noqeri/actions/runs/41280571634). Stage-2 NQRI feature parity remains unqualified. Generic cross-error-type `?`, `?.` and universal provider ABI/error parity remain incomplete. [Qualification](STAGE2_OWNED_RESULTS.md). |
| One `for-in` protocol for strings, lists, and custom iterators | **Partial** | Array/slice `for-in` passes. `Utf8Iterator` returns Unicode scalars with invalid-input detection, while `Iterator<T>` has list/slice cursor adapters. The compiler now lowers `for-in` over **`List<int>`** as well as arrays/slices in the tested backends. A Stage-0 candidate additionally accepts borrowed pointer-backed cursors whose record fields satisfy the checked `data: *T, length: usize, front: usize, back: usize` contract; it includes generic `Iterator<T>` and structurally compatible custom records (native/reference O0/O3 [CI verified](https://github.com/EMN90909/Noqeri/actions/runs/41284315127)). Unicode strings, non-contiguous generators and general user-defined `next()` dispatch remain unsupported. [Portable regression](https://github.com/EMN90909/Noqeri/actions/runs/40381689774). |
| AI tensor operations callable by ordinary Noqeri source | **Partial, tested** | Native Linux x86-64 AOT now qualifies GEMM, softmax, SGD, bounded Tape graphs, ASCII BPE, one-shot training/generation, and explicitly managed **reusable** CPU models (opaque tokens and stale-handle rejection). [Native model integration CI](https://github.com/EMN90909/Noqeri/actions/runs/40399043109). Requires explicit native linking and is not NQRI portable. |
| Full autodiff/transformer/tokenizer APIs in ordinary Noqeri | **Partial: reusable native models qualified** | Opaque reusable `u64` model handles now support train, repeated generate and explicit release, plus bounded Tape, ASCII BPE and SGD/softmax/GEMM through the native AOT ABI. [Native AI CI](https://github.com/EMN90909/Noqeri/actions/runs/40399043109). Persistent model serialization, all Tape operations, Unicode tokenization, cross-platform NQRI host services and production training remain outstanding. |
| Native x86-64 float arithmetic | **Partial, tested** | SSE2 add/sub/mul/div, comparisons and negation passed [AOT CI](https://github.com/EMN90909/Noqeri/actions/runs/40372482610). 2026-11-01: checked native SSE2 float/integer casts (including u64 and invalid-value traps) and bounded hosted six-decimal f64 printing passed native/reference comparisons at `-O0` and `-O3` [CI](https://github.com/EMN90909/Noqeri/actions/runs/41280755031). Non-Linux-x86-64 architectures and the full math library remain unqualified. |
| Portable native machine-code generation | **Partial: C11 scalar AOT, verified on six hosts plus Linux i386** | `emit-c` lowers checked scalar NIR to C11 and a host compiler produces real machine code. Native/reference O0/O3 execution passed on [Linux x64/ARM64, macOS ARM64/Intel, Windows x64/ARM64](https://github.com/EMN90909/Noqeri/actions/runs/41286345170), and separately [Linux 32-bit x86](https://github.com/EMN90909/Noqeri/actions/runs/41286571242). Unsupported NIR fails closed. This is a portable-source backend, **not** independent ELF/COFF/Mach-O object emission, general-IR support, GPU codegen, or native selfhosting. |
| Native-code self-hosting | **Not yet qualified** | Stage-2/Stage-3 *NQRI bytecode* is reproducible; no full Noqeri-written ELF/COFF/Mach-O compiler code emission and native stage rebuild proof. |
| Grammar 1.5 Stage-0 ergonomics, systems layout & machine-readable agent contracts | **Stage-0, Portable C11 & LLVM AOT verified; Stage-2 NQRI parser parity outstanding** | Stage-0 implements `fn`/`struct` aliases, `:=` / `name: Type := expr`, `[N]T`, `[v; N]`, `&T`/`&mut T`/`[]mut T`, `loop`, `for ... in a..b` / `..=`, LIFO `defer`, `if ... then ... else ...`, comprehensions, bitwise operators (`&`, `\|`, `^`, `<<`, `>>`, `~`), `wrapping.*`/`saturating.*`, `@noalloc`/`@noblock`/`@align`/`@packed`/`@bits`/`@abi`/`@section`, `raw.borrow_slice`, `import ... as ...`, `sizeof`/`alignof`, formatter styles, `--format=json\|nqon` diagnostics, and `Agent/` schema files. Verified by `noqeri-grammar-1-5-test`, `tests/grammar_1_5_feature_test.noqeri` (interpreter / `--backend=c` / `--backend=llvm` parity), `tests/grammar_1_5_invalid_noalloc.noqeri`, `noqeri doctor .`, `noqeri audit .`, `noqeri release-check .`, and `median_gate.py --isa avx2 --require-llvm`. |

## Required gate for remaining requested syntax

Each feature must demonstrate lexer/AST/type-checker, lowering, runtime,
negative diagnostics, Stage-0 / rebuilt Stage-2 behavior, sanitizers and
representative platform tests. Unsafe or ambiguous inference must be rejected,
never quietly changed to dynamic typing or undefined behavior.

Outstanding implementation and acceptance tasks are tracked in
[issue #116](https://github.com/EMN90909/Noqeri/issues/116).
The original Stage-2 corruption blocker [#115](https://github.com/EMN90909/Noqeri/issues/115)
was closed with sanitizer, reproducible NQRI rebuild and executable Stage-2
evidence. Claims about *native* selfhosting remain explicitly out of scope
of that closure.

## Contextually growable scalar lists (native/compiler candidate)

The compiler recognizes an *unannotated* local integer array initializer
which has a later direct `.append(value)` in the same or a nested lexical
`if`/`while`/`repeat` block, promoting it to a typed owned scalar list.
The compiler respects shadowed bindings. Empty `[]` literals infer `float` or
`bool` from a later scalar literal append; absent evidence they default to
`int`. This behavior passed the Stage-0, portable NQRI, Stage-2 NQRI and Linux
native AOT regression in [CI 40473181347](https://github.com/EMN90909/Noqeri/actions/runs/40473181347).
Fixed arrays with explicit `[int;N]` annotations remain unchanged.
Initial elements and appended values must be `int`; `.length()`
returns the live length. NIR emits automatic close at normal lexical-scope
exit and before explicit returns. Native Linux x86-64 AOT links the runtime
without a special flag, and both the reference interpreter and NQRI VM
recognize list operations. The runtime traps rather than silently ignoring
allocation and capacity errors. Do **not** assume automatic close on every
exceptional/control-flow escape, or support for aliases, generic types,
indexed **reads** and list `for-in` now have four-path execution evidence;
mutable indexing, nested append expressions, general `List<T>` and
full exception-safe ownership remain unimplemented.
[Executable qualification](https://github.com/EMN90909/Noqeri/actions/runs/40413683668).

## Owned list cleanup on early returns

The compiler now uses the allocation's SSA handle to close an owned
`List<int>`, rather than reloading a local variable by name. This protects
cleanup from local shadowing and reassignment hazards. Integer-status
postfix `?` expands to an explicit negative-status branch while a list
is live: it releases the owned allocations before returning the failure.
Stage-2 uses the same NIR branch/close/return sequence. Validation is
tracked by `tests/beginner_growable_try_cleanup.noqeri`; the feature is
not qualified until the native/reference/selfhost CI is green.

## Cross-runtime beginner list acceptance

The exact beginner program `let numbers = [5, 10]; numbers.append(15)`
now executes without imports or buffer mechanics. After bounded semantic
and lowering fixes, [CI 40411023807](https://github.com/EMN90909/Noqeri/actions/runs/40411023807)
passed in the Stage-0 interpreter, C++-emitted NQRI, *self-hosted Stage-2-
emitted* NQRI and Linux native AOT. The Stage-2 implementation uses eight
checked scalar ownership slots to avoid the VM's embedded-record-array bug.
The interpreter and native host limit a collection to 1,000,000 items.
The compiler preserves explicit fixed-array behavior and rejects copying
or returning an implicitly owned list. Handling negative integer-status
`?` while lists are live is validated separately; no claim of complete
exception safety or unconstrained generic ownership is made.

## Owned collection verification, 2026-10-27

* `numbers[index] = value` has end-to-end Stage-0, Stage-2 NQRI, C++ NQRI, native AOT execution coverage: [CI](https://github.com/EMN90909/Noqeri/actions/runs/40414806122).
* `numbers.pop()` and `numbers.clear()` passed the same three runtime families, including failure for empty-pop: [CI](https://github.com/EMN90909/Noqeri/actions/runs/40415393196).
* Out-of-bounds indexed assignment gets its own negative differential regression, including Stage-2 emitted bytecode. A successful build does not promise by-value `Result` errors: out-of-bounds and empty-pop currently trap.
* All these operations are limited to contextually promoted `List<int>` and do **not** constitute generic allocator-owned `List<T>`, polymorphic elements, list ownership moves, or universal compiler `for-in`.
