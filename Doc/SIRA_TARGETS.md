# Sira Target Registry & Qualification Matrix

Defined in `Tools/sira/targets.noqeri` (`nqSiraResolveTarget`, `nqSiraTargetStatus`).

| Target Spec | Canonical Triple | Status | Notes |
|---|---|---|---|
| `linux` / `x64` | `x86_64-linux-gnu` | **Qualified** | Default host native ELF64 + `cc` link |
| `arm64` / `aarch64` | `aarch64-linux-gnu` | **Qualified** | Native ELF64 + `aarch64-linux-gnu-gcc` cross-link |
| `freestanding` | `x86_64-unknown-none` | **Qualified** | Static `-nostdlib` ELF64 |
| `windows` | `x86_64-pc-windows-gnu` | Experimental | Target ID reserved; COFF/PE linking in progress |
| `macos` | `x86_64-apple-darwin` | Experimental | Target ID reserved; Mach-O linking in progress |
| `wasm` | `wasm32-unknown-unknown` | Experimental | Target ID reserved |
| `riscv64` | `riscv64-unknown-elf` | Unsupported | Rejected explicitly at build time |
