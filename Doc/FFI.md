# FFI, embedding and bindings

Noqeri separates two contracts that must not be confused.

## Stable embedding ABI: ABI v2

`Include/noqeri/abi.h` is the stable C-facing embedding boundary. Hosts negotiate `noqeri_abi_version()`, populate the ABI-v2 service table, and execute source through `noqeri_run_source`. The ABI is versioned and structures use `struct_size` so compatible fields can be appended without silently changing the meaning of older fields.

Ownership rules are intentionally explicit:

- `noqeri_abi_string` is a pointer plus byte length; it does not imply NUL termination.
- Arguments supplied to a host callback are borrowed for the duration of that callback. Copy them before retaining them.
- A string returned from a host service remains provider-owned long enough for the runtime to copy it immediately; ownership is not transferred to the runtime unless a future API explicitly says so.
- `noqeri_abi_error.message` is borrowed. Copy it if the host needs it after the call boundary.
- status `0` means success; non-zero values represent failure. Do not overload pointer/null conventions as hidden error channels.
- allocator ownership never crosses the boundary implicitly. The component that allocates memory owns its release unless an ABI function documents a matching release operation.

These conventions apply to C hosts, dynamic-library hosts and future language bindings around ABI v2.

## Secure compiler profile

Use `noqeri check --secure app.noqeri` for release-facing source checks. In
addition to the ordinary safe default, this profile requires every foreign
declaration to use the explicit stable marker `@abi("C")`; calls must still be
isolated in `unsafe { ... }`. Declarations without an ABI marker remain
available to legacy integrations only when they are compiled outside the
secure profile.

## Qualified portable C callback ABI

The portable C backend (`--backend=c`) now qualifies a narrow, explicit C boundary:

- `@abi("C") export function` emits a real C prototype for scalar parameters/returns and pointer parameters.
- A pointer to a Noqeri `record` is passed as `void *`; the host owns the record definition and must match Noqeri's field order, widths and alignment.
- Callbacks may return scalar status values. Borrowed pointers and strings remain valid only for the documented callback duration.
- Aggregate-by-value parameters/returns, implicit ownership transfer, exceptions and the ordinary LLVM/native symbol path are not part of this guarantee.
- Every host-facing record boundary must ship a C mirror plus offset/size assertions and a cross-platform fixture.

This is the contract used by Aroeno: Noqeri owns policy and dispatch, while C/Rust provide transport, PostgreSQL, crypto, TLS and other capabilities through typed callbacks. It does not make arbitrary native symbols portable; use the portable C backend and the explicit `@abi("C")` marker.

## Binding generation

`Tools/ffi/noqeri-bindgen.mjs` reads a deliberately small JSON interface and emits a Noqeri declaration file plus a C header. Native C prototypes are placed behind `NOQERI_EXPERIMENTAL_NATIVE_EXPORT_ABI` so users must opt into the unfinished native-export contract.

Example:

```json
{
  "schema": 1,
  "module": "demo.host",
  "imports": [
    {"name":"host_now_ms","params":[],"returns":"i64"}
  ],
  "exports": [
    {"name":"demo_add","params":[{"name":"a","type":"int"},{"name":"b","type":"int"}],"returns":"int"}
  ]
}
```

Generate bindings with:

```sh
node Tools/ffi/noqeri-bindgen.mjs examples/ffi/interface.json --out=build/ffi
```

The initial generator accepts scalar ABI-friendly types only: `void`, `bool`, `int`, `i64`, `u64`, `usize`, `isize`, `float`, `f64`, and `string`. Record pointers for application-specific callbacks are intentionally hand-mirrored and checked with C `_Static_assert`s; the generator does not guess aggregate layout.

## Remaining stable-FFI gate

Before Noqeri can advertise arbitrary native functions as stable C ABI, the backend must have cross-platform conformance tests for calling convention, integer/float registers, stack alignment, struct layout/padding, callbacks, string ownership, errors, dynamic libraries and Windows/Linux/macOS symbol behavior. Header generation is tooling; those backend tests are the compatibility proof.
