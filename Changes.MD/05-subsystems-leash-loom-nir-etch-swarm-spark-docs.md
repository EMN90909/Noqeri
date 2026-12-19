# Change 05: Core Subsystems Documentation (Leash, Loom, NIR, Etch, Swarm & Spark)

**Date:** December 19, 2026
**Author:** Noqeri Autonomous Compiler Maintenance Engineer (`EMN90909`)
**Component:** Architecture & Subsystem Documentation (`Doc/reference/subsystems.md`)

## Changes
1. **Added `Doc/reference/subsystems.md`:** Documented all six core subsystems (**Leash**, **Loom**, **NIR**, **Etch**, **Swarm**, and **Spark**) grounded in `Include/noqeri/toolchain.hpp`, `Include/noqeri/nir.hpp`, `Include/noqeri/leash_runtime.h`, `Include/noqeri/compute.hpp`, `Include/noqeri/compute_runtime.h`, and `Compiler/gpu_backend.cpp`.
2. **Updated Navigation & Indexes:** Added `Doc/reference/subsystems.md` and expanded subsystem tables in `Doc/TOOLCHAIN.md`, `Doc/README.md`, `llms.txt`, and `llms-full.txt`.

## Verification
- `sh scripts/verify_repository.sh`: PASSED
- `./build/noqeri doctor .`: PASSED
- `node tests/version-track.test.mjs` & `node tests/release-qualification.test.mjs`: PASSED
