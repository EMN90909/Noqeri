# NQONL — Noqeri Object Notation Lines

Apache-2.0 licensed, pure Noqeri implementation of the strict object-only 0.1 grammar. This is experimental source, not a qualified release.

```nqonl
id=1 name=Noqeri active=true tags=[ai native]
id=2 name="Noqeri AI" active=true
```

Import `Lib/std/nqonl.noqeri` with the Noqeri compiler. `nqonl_validate_record(bytes)` returns 0 or a negative status; `nqonl_to_json(bytes, destination)` returns bytes written or a negative status. The conversion preserves number lexemes, including large integers, without floating-point conversion. A negative result invalidates any partially written destination. Caller must supply disjoint source and destination buffers. `nqonl_line_end` locates LF in a buffered chunk; it does not implement streaming I/O. Limits: 1 MiB record, depth 32, 1024 simultaneously active keys, 4096-byte primitive numeric lexemes. Duplicate decoded keys are rejected. No executable input. See https://github.com/EMN90909/NQONL/blob/fabfc2b1e5341e1228cd338b73d121fd627119c4/SPEC.md for the target grammar. Canonical writer, full streaming, structured errors, schema, indexing, compression, external bindings, CLI, and NQNX integration are outstanding. Legacy JavaScript Noqeri dialect is intentionally unchanged.

Run `noqeri check tests/nqonl_native.noqeri` and `noqeri run tests/nqonl_native.noqeri -O0`; expected printed output: 0. CI builds the compiler from this checkout. No local compiler qualification is claimed.

Vendored source revision: fabfc2b1e5341e1228cd338b73d121fd627119c4
