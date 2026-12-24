# Maintenance Cycle 12: C++ Compiler Effect Hardening, Target Expansion & REV-Embedded Profile

## 1. Compiler Effect & Optimizer Hardening (C++ Baseline)
- **Built-in Embedded & Effect Declarations** (`Compiler/type_checker.cpp`):
  - Pre-registered built-in hardware & runtime effect namespaces (`Clock`, `Random`, `GPIO`, `I2C`, `SPI`, `UART`, `Timer`, `ADC`, `MMIO`) with typed method signatures in type-checker setup, and scoped `NQR-R4006` diagnostics to function bodies so top-level `print(...)` and declarations work cleanly with effect-using calls.
- **First-Class Effect Barrier Enforcement Across All NIR Backends**:
  - `Compiler/optimizer.cpp`: Classified `NirOp::EffectCall` inside `sideEffect()` and across all 8 optimization/CSE/DCE/LICM barriers so distinct effect calls (e.g. repeated `Sensor.read()` / `ADC.sample()`) are never merged or eliminated.
  - `Compiler/toolchain.cpp`: Added `NirOp::EffectCall` to `CheckedIrEvaluator::validate` and Leash ownership scope validation.
  - `Compiler/nqri_backend.cpp`: Added `NirOp::EffectCall` handling to NQRI expansion counting and lowering.
  - `Compiler/portable_c_backend.cpp`: Added `NirOp::EffectCall` to call collection and runtime dependency scanning.
  - `Include/noqeri/direct_llvm.hpp`: Added `NirOp::EffectCall` emission case in Direct LLVM backend.
- **Embedded Target Expansion** (`Include/noqeri/targets.hpp`, `Compiler/linker.cpp`):
  - Added `Architecture::ArmThumb`, `Architecture::RiscV32`, `ObjectFormat::Elf32`, and targets `aarch64-unknown-linux`, `thumbv6m-none-eabi` (RP2040 Cortex-M0+), `thumbv7em-none-eabihf` (STM32 Cortex-M4/M7), `arm-none-eabi`, and `riscv32-unknown-none`.

## 2. REV-Embedded Freestanding Profile & Smart Irrigation Example
- **`Include/noqeri/rev_embedded.h`**:
  - Zero-heap, zero-filesystem freestanding C11 runtime/recorder header (`NqRevEmbEvent` = 24 bytes; `NqRevEmbTrace` = 808 bytes at default capacity 32 — fits easily inside constrained MCU SRAM).
  - Supports both `NQ_REV_EMB_POLICY_STOP_ON_FULL` and `NQ_REV_EMB_POLICY_RING_OVERWRITE`, explicit `isr_depth` tracking, power-loss safety (`NQ_REV_EMB_FLAG_COMMITTED` commit flag set after payload write), and CRC-32 integrity protection over the immutable 24-byte header + valid events while keeping mutable replay state (`replay_cursor`, `suppressed_outputs`, `mode`, `isr_depth`) outside the CRC digest.
  - Output suppression helper `nq_rev_emb_allow_output()` blocks physical actuator/GPIO/UART writes during `NQ_REV_EMB_MODE_REPLAY` while preserving trace correspondence.
  - Length-validated wire serializer/deserializer that strictly rejects trailing bytes and corrupt CRCs.
- **`Lib/embedded/peripherals.noqeri` & `examples/smart_irrigation/main.noqeri`**:
  - Defined typed embedded peripheral interfaces (`GPIO`, `I2C`, `SPI`, `UART`, `Timer`, `ADC`, `MMIO`) and a deterministic smart irrigation controller example that records noisy ADC sensor spikes, applies a 3-sample median filter, and replays recorded traces on host with physical valve outputs suppressed.

## 3. Verification
- Added `tests/cpp/rev_embedded_irrigation_test.cpp` (registered as CTest `noqeri-rev-embedded-irrigation`) and `-O3` effect-preservation regression test in `tests/cpp/rev_language_core_test.cpp`.
- Verified freestanding C11 compilation (`gcc -x c -std=c11 -ffreestanding -nostdlib -Wall -Wextra -Werror -O2 -I. -c Include/noqeri/rev_embedded.h`) with 0 undefined symbols (`nm -u` empty) and 808-byte trace footprint.
- Added CI coverage in `.github/workflows/rev.yml` (`noqeri-rev-embedded-irrigation-test` across Linux/macOS/Windows/ARM64 plus freestanding header check).
