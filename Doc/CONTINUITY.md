# Noqeri Continuity (ROC + LSE + TIB)

Noqeri Continuity is a pure-Noqeri compiler-enforced verification subsystem built directly into the Selfhost NIR pipeline (`Compiler/selfhost/continuity*.noqeri`, `roc.noqeri`, `lse.noqeri`, `tib.noqeri`).

## Shared Effect Taxonomy

REV (`rev.noqeri`) and ROC (`roc.noqeri`) share a single canonical effect-category taxonomy (`nqEffectCat*` in `continuity.noqeri`):
- `Stdout` (`0x800`), `FileSystem` (`0x4`), `Network` (`0x8`), `Clock` (`0x1`), `Random` (`0x2`)
- Hardware: `Gpio` (`0x10`), `I2c` (`0x20`), `Spi` (`0x40`), `Uart` (`0x80`), `Timer` (`0x100`), `Adc` (`0x200`), `Mmio` (`0x400`)
- `Unknown` (`0x1000`): fail-closed — unrecognized or dynamic effects never silently map to harmless or another capability.

## Subsystems

1. **ROC — Resource & Operational Contracts (`roc.noqeri`)**
   - Parses `// @roc(caps=..., mem=..., tasks=..., replay=true)` source contracts and computes interprocedural call-graph capability closure (including recursive functions and SCCs) using dynamically sized `mmap` hash tables.
   - Contract is one standalone line-comment directive; duplicate contracts and unknown capability names are rejected. Strings and block comments cannot grant capabilities.
   - Enforces static compile-time capability contracts, `mem=` stack-allocation byte budgets, `tasks=` static spawn-site budgets, `file_open`/`file_close` release balance, and `replay=true` FFI restrictions; rejects violations with `NQR-ROC1002` (`-975`).

2. **LSE — Live State Evolution (`lse.noqeri`)**
   - Discovers versioned records (`record StateV1 { ... }`, `record StateV2 { ... }`) using dynamically growable `mmap` tables (no 64-schema or 32-field limits).
   - Supports scalars (`i8..i64`, `u8..u64`, `int`, `isize`, `usize`, `f32`, `f64`/`float`, `bool`, `string`), nullables (`?T`), pointers (`*T`), slices (`[]T`), fixed arrays (`[T; N]`), and named/nested record types (checked by `typeSym`).
   - Supports cross-release schema persistence (`continuity snapshot <src> <lock>` and `--schema-lock <lock>`, integrated automatically when `lse.lock` is present in Sira projects), rejecting in-place mutation of shipped versions and incompatible evolutions without migration (`NQR-LSE1003` / `-976`).
   - Verifies executable migration function presence when declared via `// @lse(from=X, to=Y, fn=migrate_fn)`.

3. **TIB — Typed Interoperability Boundaries (`tib.noqeri`)**
   - Validates `extern` C, Rust (`@abi("Rust")`), and Zig (`@abi("Zig")`) declarations against `// @tib(own=borrowed|owned|transferred, ret=..., caps=...)` using dynamically growable ownership tables (no 16- or 64-parameter ceiling).
   - Ownership annotations must immediately precede their own declaration; exact ownership tokens are counted and their directions retained. Multiline signatures are inspected.
   - Rejects variadic foreign signatures and unannotated pointer/slice parameters or pointer returns (`NQR-TIB1004` / `-977`), and propagates foreign capabilities into ROC.

## CLI Commands

```bash
noqeri-stage4-native continuity selftest [--json]
noqeri-stage4-native continuity check [--json] [--schema-lock lse.lock] <source.noqeri>
noqeri-stage4-native continuity inspect [--json] <source.noqeri>
noqeri-stage4-native continuity verify [--json] <source.noqeri>
noqeri-stage4-native continuity snapshot <source.noqeri> <lse.lock>
noqeri-stage4-native continuity explain <NQR-ROC1002|NQR-LSE1003|NQR-TIB1004>
```

## Boundaries of qualification

- ROC enforces compiler-observed capabilities and static compile-time budgets (`mem=` stack allocations, `tasks=` static spawn sites, `file_open`/`file_close` balance) across all native compile entry points. It is a static verifier, not an OS runtime sandbox or cgroup memory/process quota for arbitrary native/FFI code.
- LSE verifies versioned-record compatibility both within a codebase and across releases via persisted schema locks, and verifies declared migration function definitions (`fn=...`). Transactional state migration and rollback remain application/runtime responsibilities (qualified by executable migration/rollback tests).
- TIB checks foreign signature ownership annotations, return-pointer ownership, ABI tags, and propagated capabilities, and is qualified against real compiled C, Rust, and Zig aggregate/pointer boundaries. A static annotation cannot formally prove that arbitrary external foreign machine code obeys ownership invariants internally.
