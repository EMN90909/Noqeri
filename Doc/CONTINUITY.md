# Noqeri Continuity (ROC + LSE + TIB)

Noqeri Continuity is a pure-Noqeri compiler-enforced verification subsystem built directly into the Selfhost NIR pipeline (`Compiler/selfhost/continuity*.noqeri`, `roc.noqeri`, `lse.noqeri`, `tib.noqeri`).

## Shared Effect Taxonomy

REV (`rev.noqeri`) and ROC (`roc.noqeri`) share a single canonical effect-category taxonomy (`nqEffectCat*` in `continuity.noqeri`):
- `Stdout` (`0x800`), `FileSystem` (`0x4`), `Network` (`0x8`), `Clock` (`0x1`), `Random` (`0x2`)
- Hardware: `Gpio` (`0x10`), `I2c` (`0x20`), `Spi` (`0x40`), `Uart` (`0x80`), `Timer` (`0x100`), `Adc` (`0x200`), `Mmio` (`0x400`)
- `Unknown` (`0x1000`): fail-closed — unrecognized or dynamic effects never silently map to harmless or another capability.

## Subsystems

1. **ROC — Resource & Operational Contracts (`roc.noqeri`)**
   - Parses `// @roc(caps=...)` source contracts and computes interprocedural call-graph capability closure (including recursive functions and SCCs).
   - Contract is one standalone line-comment directive; duplicate contracts and unknown capability names are rejected. Strings and block comments cannot grant capabilities.
   - Rejects unauthorized or unknown capabilities with `NQR-ROC1002` (`-975`).

2. **LSE — Live State Evolution (`lse.noqeri`)**
   - Discovers versioned records (`record StateV1 { ... }`, `record StateV2 { ... }`) and `// @lse(migrate=true)` annotations from `.noqeri` source.
   - Compares versions independent of declaration order, including semicolon-separated fields. Computes deterministic 64-bit schema fingerprints and checks widening, defaulted new fields, or an explicit migration declaration (`NQR-LSE1003` / `-976`).

3. **TIB — Typed Interoperability Boundaries (`tib.noqeri`)**
   - Validates `extern` C ABI declarations against `// @tib(own=borrowed|owned|transferred, caps=...)`.
   - Ownership annotations must immediately precede their own declaration; exact ownership tokens are counted and their directions retained. Multiline signatures are inspected.
   - Rejects variadic foreign signatures and unannotated pointer/slice parameters (`NQR-TIB1004` / `-977`), and propagates foreign capabilities into ROC.

## CLI Commands

```bash
noqeri-stage4-native continuity selftest [--json]
noqeri-stage4-native continuity check [--json] <source.noqeri>
noqeri-stage4-native continuity inspect [--json] <source.noqeri>
noqeri-stage4-native continuity verify [--json] <source.noqeri>
noqeri-stage4-native continuity explain <NQR-ROC1002|NQR-LSE1003|NQR-TIB1004>
```

## Boundaries of qualification

- ROC verifies recognized compiler-observed capabilities; RAM and concurrency fields are metadata placeholders, not runtime quotas. It is not a sandbox or security boundary for arbitrary raw FFI.
- LSE checks the supported scalar versioned-record schema subset; the migration marker is a declaration, not proof that a migration executes or preserves state. No automatic rollback or live database migration is supplied by this check.
- TIB checks the tested C declaration subset and ownership annotation syntax/count; it does not prove foreign code respects ownership or qualify arbitrary aggregate ABI or Rust/Zig source ABI.
