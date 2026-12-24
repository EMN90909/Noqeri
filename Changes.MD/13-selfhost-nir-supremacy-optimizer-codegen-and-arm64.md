# Maintenance Cycle 13: Self-Hosted Compiler NIR Supremacy, O(N) Optimizer, Deep REV & AArch64 Backend

## 1. Deep REV Language Integration in Self-Hosted Compiler (`Compiler/selfhost/`)
- **Syntax, Lexing & AST** (`lexer.noqeri`, `ast.noqeri`, `parser_stmt.noqeri`):
  - Added `@` attribute punctuation, `fn` keyword alias, `->` return type annotations, `uses` effect lists on functions, `unsafe { ... }` scoped blocks, and `effect Name { op(...) -> T }` declarations (`nqAstEffect = 32`, `nqAstFlagEffect = 128`).
- **Semantic Analysis & Lowering** (`semantic_program.noqeri`, `lower.noqeri`):
  - Enforces active effect permissions (`activeEff0..7`) at compile time inside pure/effect-annotated functions (rejecting undeclared effect calls closed with status `-209`), lowers `effect` calls to dedicated `nqNirEffectCall = 48` / `nqNirFlagEffect = 32` NIR instructions, and skips host-only `extern fn` / `effect` definitions during codegen lowering.
- **Independent NIR Verifier & Compatible NQRI Serialization** (`nir.noqeri`, `pipeline.noqeri`, `nqri_writer.noqeri`):
  - Implemented `nqNirVerifyProgram` directly in `Compiler/selfhost/nir.noqeri` and wired it into `nqPipelineCompileToNir` to validate instructions, registers, branch/jump targets, and effect invariants before backend emission.
  - Mapped `nqNirEffectCall` (`48`) to wire `(opcode=21, flags |= nqNirFlagEffect)` in `nqri_writer.noqeri` for backward compatibility with `Runtime/native/nqri_vm_part2.inc` (`<= 47`).

## 2. O(N) Optimizer & CSE Pass (`Compiler/selfhost/optimizer.noqeri`)
- Replaced quadratic backward constant scanning with an $O(N)$ epoch-scoped `nqOptimizerCopyPropAndFoldBlock` pass plus straight-line local CSE (64-entry table per block).
- Enforced strict barrier resets on `Label`, `Jump`, `Branch`, `Call`, `EffectCall`, `Store`, `StoreMemory`, `Asm`, and side-effecting opcodes (`nqNirInstructionHasSideEffect`) so observable effects and stateful loads/stores are never merged or reordered.

## 3. Native x86-64 Codegen Improvements & New Native AArch64 ELF64 Backend
- **x86-64 Codegen Optimization** (`Compiler/selfhost/native_x64.noqeri`):
  - Added single-def `ConstI64` propagation into `add`/`sub`/`cmp` imm32 and power-of-2 left-shifts (`shl`), greedy top-5 callee-saved GPR allocation (`rbx`, `r12`–`r15`), `raxReg` redundant load elimination, `_`-mangled effect/external symbols (`Effect.op` -> `Effect_op`), proper 0-arg `EffectCall` handling (distinct from type zero-init), `nqNativeMainCompileArm64` raw-pointer slice support, and consistent `noqeri_entry` symbol export.
- **Standalone Native AArch64 Backend** (`Compiler/selfhost/native_arm64.noqeri`, `native_pipeline.noqeri`, `Runtime/native/selfhost_native_rt.c`):
  - Implemented pure Noqeri `nqArm64WriteModule64` emitting standard AArch64 ELF64 relocatable objects (`EM_AARCH64 = 183`, AAPCS64 callee-saved `x19`–`x23`, `R_AARCH64_CALL26 = 283`) targeting Linux AArch64 and `aarch64-unknown-none`.
  - Exposed `nqNativeMainCompileArm64` and `compile-arm64` / `compile-manifest-arm64` subcommands in `Runtime/native/selfhost_native_rt.c` alongside lightweight app runtime `Runtime/native/selfhost_app_rt.c`.
- **Targets & ABI** (`targets.noqeri`, `abi.noqeri`, `object_formats.noqeri`, `backend.noqeri`):
  - Synchronized freestanding x86-64, AArch64 bare metal, `thumbv6m-none-eabi`, `thumbv7em-none-eabihf`, `arm-none-eabi`, and `riscv32-unknown-none` target metadata and `nqNirEffectCall` backend legality classification.

## 4. Verification
- **Native Reproducibility (`scripts/bootstrap-native.sh`)**: Stage 4 and Stage 5 ELF64 objects (`1342938` bytes, SHA-256 `a35f9ef5d3acd4999707321135101ecd2d8433e1991a5ed9fcb6c21b674e3902`) and linked executables are 100% bit-for-bit identical; `trusted-stage2-native.o` and `trusted-stage2-native.sha256` updated.
- **Selfhost REV & ARM64 QEMU Smoke (`tests/selfhost_rev_arm64_test.sh`)**: Verified undeclared effect rejection (`-209`), 2-call effect non-merging (`Sensor.read()` sum = `30`), `smart_irrigation/main.noqeri` x86-64 & AArch64 ELF64 object emission (`ADC_sample`, `Timer_micros`, `GPIO_write`, `UART_writeByte`), and QEMU `qemu-aarch64` execution of `bench_modulo.noqeri` (`4979997198`).
