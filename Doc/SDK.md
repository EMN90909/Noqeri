# Noqeri SDK — developer preview

> **Current SDK version: Noqeri v0.1.6.1 (main).** Language and Stash compatibility remain v0.1.6. Published packages and platform qualification must be checked independently. See [current implementation status](SYNTAX_IMPLEMENTATION_STATUS.md) and [changelog](../CHANGELOG.md).

The Noqeri SDK is the installable distribution of the Noqeri language. Select an archive or native installer for your host operating system and CPU. Older v0.1.4 release assets are historical and are not retroactively repackaged.

## Included components

| Component | Installed location | Purpose |
| --- | --- | --- |
| Compiler and CLI | bin/noqeri (.exe on Windows) | Source checking, interpretation, compilation, assembly, linking and project scaffolding |
| Runtime | bin/noqeri-nqri plus share/noqeri/Runtime | NQRI bytecode execution and native runtime sources |
| Standard library | share/noqeri/Lib/std | Sources for strings, collections, files, HTTP and networking |
| Package manager | bin/noqeri-pkg (.exe on Windows) | Registry package addition, installation, resolution, vendoring and auditing |
| Build tools | bin/noqeri-web, CLI build and build-exe, include/noqeri | Native build tooling and experimental web compiler |

## Stash packaging and publishing

The SDK's package tool produces a deterministic **Noqeri Stash** (`.stash`),
also called the Stash Distribution Layer. It is a gzip-compressed `ustar`
archive containing `package.noqeri`, the declared entry source, supporting
`.noqeri` modules, documentation and tests. Archives are path-checked,
bounded, reproducible and SHA-256 addressed.

```sh
noqeri pkg pack ./my-library target/my-library-0.1.0.stash
NOQERI_PRIVATE_REGISTRY_URL=https://registry-private.example \
NOQERI_REGISTRY_TOKEN=nq_... \
noqeri pkg publish ./my-library target/my-library-0.1.0.stash
```

Publishing sends the archive and its manifest to the private Supabase-backed
registry. Public discovery remains read-only: approved releases are mirrored
into the public registry catalog and are downloaded as immutable `.stash`
artifacts. Package installation never executes package code or install hooks.

CMake installs all five components into the portable archives and system packages. The SDK does not claim that every standard-library module or native code-generation backend is production-complete.

## Install and first project

Archive names: noqeri-sdk-vVERSION-linux-x86_64.tar.gz, noqeri-sdk-vVERSION-windows-x86_64.zip. Native installers: noqeri-sdk-VERSION-linux-x86_64.deb, .rpm, etc. Extract an archive, put its bin directory on PATH, then run:

    noqeri --version
    noqeri new hello
    cd hello
    noqeri check src/main.noqeri
    noqeri run src/main.noqeri
    noqeri build-exe src/main.noqeri build/hello

Run the generated executable (on Windows, use build/hello.exe). `build` and
`build-exe` use the unified LLVM AOT backend by default; select `-O0` through
`-O3`, `--isa=generic|sse4.2|avx2|avx512|neon`, and `--thinlto` as needed.
`--static` enables Loom single-binary linking. The checked portable-C backend
remains available explicitly with `--backend=c` for constrained hosts. LLVM
builds require Clang; unsupported configurations fail closed rather than
silently selecting a different backend.

## Install libraries from noqeri-registry

    noqeri pkg add noqeri/components@0.2.1
    noqeri pkg install
    noqeri pkg resolve src/main.noqeri
    noqeri pkg vendor
    noqeri pkg audit

The package manager is a **native executable; Node.js is not required to install, resolve, vendor or audit registry packages**. Online registry access requires an SDK build with libcurl for HTTPS (SHA-256 is built into the native tool); libcurl is optional for constrained cross-target builds, where online commands fail explicitly. Cached packages use the existing registry-v1 SHA-256 digest and `noqeri-lock 3` format. Set `NOQERI_OFFLINE=1` to disable networking; configure `NOQERI_REGISTRY_INDEX`, `NOQERI_REGISTRY_CONTENTS`, and `NOQERI_HOME` as needed. The native client is a bootstrap host adapter pending full self-hosting in Noqeri.

Noqeri-UI supplies the noqeri/components library through the registry. Noqeriweb is the documentation/website repository, not a bundled language runtime. Package import resolution does not yet automatically link arbitrary third-party packages into every native backend.

## Release verification

Each SDK archive must contain the compiler, VM, stdlib sources, package CLI and dependencies, web build tool, public headers and this guide. Release packaging rejects unsafe archive members, missing components, and inconsistent source commits. Checksums identify download contents but do not replace publisher signatures. Cross-built targets should be described as build-only until executed on their target machine. Android APK is a separate debug-signed editor app, not an SDK archive.

Read Doc/DISTRIBUTION.md for the platform matrix, installer commands and security limitations.

**Implementation note:** The registry validation and bounds policy is now also expressed as Noqeri source in `Lib/std/registry.noqeri` for self-hosting. The current executable still uses a native C++ bootstrap adapter for the network, filesystem, manifest and SHA-256 operations, without JavaScript or Node.js. A completely self-hosted `.noqeri` implementation is not yet available; native runtime parity and cross-platform verification remain future work. An optional libcurl build dependency is distinct from a Node.js runtime dependency.

## SDK 0.1.6 ecosystem commands

- `noqeri stashes search QUERY` and `noqeri pkg install` use the native Stashes client; configure `NOQERI_STASHES_URL` if needed.
- `noqeri mcp start` starts the installed native MCP server over stdio. Configure a client with command `noqeri` and args `["mcp", "start"]`; this does not create an HTTP listener.
- Hosted MCP transport uses Walsor (formerly Prowl). `WALSOR_URL` takes precedence over the legacy `PROWL_URL` and `NOEMCP_URL` environment variables. Hosted tunnel qualification is separate from local stdio qualification.
- `noqeri build --remote check src/main.noqeri` uses the cloud-build API. `NOQERI_CLOUD_URL` overrides the service base URL; `noqeri gantry` is the legacy alias. Do not treat an API-generated domain or a source hash as a deployed endpoint or downloadable binary. Production isolation and authentication must be separately qualified.
- Portable and native SDK packages include NQNX, NQON, NQONL and NQSV reference adapters under `share/noqeri/runtime`, their format guides and the native NQNX header and NQSV source. JavaScript reference adapters require a compatible JS host; the native compiler/package manager do not require Node.js.
