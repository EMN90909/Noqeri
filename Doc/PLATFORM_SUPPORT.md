# Platform Support (Noqeri v0.1.5.7)

The hosted compiler frontend, lexer, parser, type checker, Leash verifier, NIR optimizer, interpreter, and ABI v2 library are written in C++17 and tested on **Linux**, **macOS**, and **Windows**.

## Host Compiler Platforms

| Platform | Architecture | Hosted Compiler | Self-Host NQRI VM |
| --- | --- | --- | --- |
| **Linux** | `x86_64`, `aarch64` | Supported (GCC/Clang + CMake) | Supported (`noqeri-nqri`) |
| **macOS** | `x86_64`, `arm64` (Apple Silicon) | Supported (Clang + CMake) | Supported (`noqeri-nqri`) |
| **Windows** | `x86_64`, `arm64` | Supported (MSVC/Clang + `scripts/build.ps1`) | Supported (`noqeri-nqri.exe`) |

## Compilation Targets & Backends

| Backend / Target | Command | Notes |
| --- | --- | --- |
| **LLVM AOT / Loom** | `noqeri build-exe`, `noqeri build` | Static single-binary executables (`--static`, `--thinlto`), optional `--libc=musl` on Linux for ~384 KB RSS floor. |
| **Portable C11 Compat** | `noqeri emit-c`, `noqeri build-exe --backend=c`, `noqeri build-lib` | Generates checked C11 for host or cross-target C compilers and shared/static libraries. |
| **Freestanding x86-64 (ABI v2)** | `noqeri build --freestanding` | Exports `noqeri_entry(const noqeri_abi*)` with zero Linux syscalls, `_start`, or libc dependencies. |
| **NQRI Bytecode VM** | `noqeri nqri` | Portable bytecode format used for cross-platform execution and Stage-2/Stage-3 self-hosting. |
| **WebAssembly** | `noqeri wasm` | Direct scalar NIR-to-WASM module emission. |
| **WebGPU WGSL / Compute** | `noqeri shader`, `noqeri compute-wgsl` | Compute, vertex, and fragment WGSL shader emission. |
| **Native Web** | `noqeri web frontend\|app\|backend` | JS-free HTML/CSS static output and native HTTP server. |

## ISA & Linker Customization

- Select SIMD/ISA capabilities explicitly with `--isa=generic|sse4.2|avx2|avx512|neon`.
- Configure an external assembler for freestanding objects via `NOQERI_NATIVE_ASSEMBLER` and `noqeri assemble <asm> <object> [target]`.
- Inspect active target contracts and toolchain capabilities at any time with `noqeri targets` and `noqeri toolchain`.

See [ABI v2](ABI.md), [Freestanding Target](FREESTANDING.md), and [Native Targets](NATIVE_TARGETS.md) for details.
