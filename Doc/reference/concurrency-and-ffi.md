# Concurrency, FFI & Systems Targets (Noqeri v0.1.5.7)

Noqeri scales from everyday applications to freestanding bare-metal targets, C interoperability, and multi-core concurrency.

---

## 1. Concurrency & Thread Safety

- **Threads & Synchronization:** `import "std/thread"`, `"std/sync"`, `"std/atomic"`, `"std/channel"`
- **Async / Cooperative Tasks:** `import "std/task"`, `"std/future"`, `"std/event"`, `"std/scheduler"`
- **Compile-Time Race Prevention:** `SendSyncChecker` rejects non-sendable or aliased references escaping across thread boundaries.
- **Dynamic Race & Overflow Verification:** Run tests under ThreadSanitizer and checked arithmetic:

```sh
node Runtime/noqeri-quality.mjs test --race tests
node Runtime/noqeri-quality.mjs test --overflow tests
node Runtime/noqeri-quality.mjs run --check-memory app.noqeri
```

---

## 2. C ABI & Foreign Function Interface (FFI)

### Exporting & Importing Symbols

```noqeri
// Export a symbol for C/native callers
export fn add_i64(a: i64, b: i64): i64 {
    return a + b
}

// Import an external C symbol
extern fn c_abs(x: i32): i32
```

### Generating Bindings (`noqeri bindgen`)

Generate `.noqeri` FFI declarations automatically from C, C++, or Zig headers:

```sh
noqeri bindgen include/mylib.h -o src/mylib_ffi.noqeri
```

### Building Shared & Static Libraries

```sh
noqeri build-lib src/lib.noqeri build/libmylib.so
noqeri build-lib src/lib.noqeri build/libmylib.a --static
```

### Layout & Effect Attributes

- `@packed` — Pack record fields without padding.
- `@align(N)` — Enforce explicit byte alignment.
- `@noalloc` — Assert function performs no heap allocation.
- `@noblock` — Assert function performs no blocking operations.
- `*volatile T` — Prevent compiler reordering/elision on memory-mapped hardware registers.

---

## 3. Native, Freestanding & Static `musl` Builds

| Mode | Command | Output |
| --- | --- | --- |
| **Standalone Host Executable (Loom)** | `noqeri build-exe app.noqeri app --release` | Statically linked binary (`--thinlto`, `-O3`). |
| **Static `musl` Binary (Linux)** | `noqeri build-exe app.noqeri app --release --libc=musl` | Ultra-low RSS (~384 KB floor) static executable. |
| **Portable C11 Output** | `noqeri emit-c app.noqeri out.c` | Checked C11 source for external toolchains. |
| **Freestanding Assembly** | `noqeri build app.noqeri out.s --freestanding` | Exports `noqeri_entry(const noqeri_abi*)` with zero OS/libc assumptions. |
| **WebAssembly** | `noqeri wasm app.noqeri out.wasm` | Direct scalar NIR-to-WASM module. |

See [ABI v2](../ABI.md), [FFI](../FFI.md), [Low-Level Control](../LOW_LEVEL_CONTROL.md), and [Platform Support](../PLATFORM_SUPPORT.md) for full details.
