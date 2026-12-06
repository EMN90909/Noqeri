# NQONL — Noqeri Object Notation Lines

Apache-2.0 licensed, pure Noqeri implementation of the strict object-only 0.1 grammar. This is experimental source, not a qualified release.

```nqonl
id=1 name=Noqeri active=true tags=[ai native]
id=2 name="Noqeri AI" active=true
```

Import `Lib/std/nqonl.noqeri` with the Noqeri compiler. `nqonl_validate_record(bytes)` returns 0 or a negative status; `nqonl_to_json(bytes, destination)` returns bytes written or a negative status. The conversion preserves number lexemes, including large integers, without floating-point conversion. A negative result invalidates any partially written destination. Caller must supply disjoint source and destination buffers. `nqonl_from_json(bytes, destination)` encodes a JSON object as compact NQONL with decoded Unicode, safe quote omission and exact number lexemes. `nqonl_write_json_line` adds LF. `nqonl_stream_byte(buffer, used, byte, next)` assembles bounded records across arbitrary chunks with CRLF support; the caller validates each completed record and controls I/O/backpressure. At EOF, validate the remaining nonempty bytes as one record without stripping CR. `nqonl_line_end` locates LF in a buffered chunk. Limits: 1 MiB record, depth 32, 1024 simultaneously active keys, 4096-byte primitive numeric lexemes. Duplicate decoded keys are rejected. No executable input. See https://github.com/EMN90909/NQONL/blob/681965489b403aef014179a8097b92cd6a15522e/SPEC.md for the target grammar. File/iterator wrappers, structured line/byte errors, schema, indexing, compression, external bindings, CLI and NQNX integration are outstanding. The encoder and byte-stream accumulator are experimental until native CI passes. Legacy JavaScript Noqeri dialect is intentionally unchanged.

Run `noqeri check tests/nqonl_native.noqeri` and `noqeri run tests/nqonl_native.noqeri -O0`; expected printed output: 0. CI builds the compiler from this checkout. No local compiler qualification is claimed.

Vendored source revision: 187988b75401ce74e4735aca7514ae7b90240c5b

The portable C11 AOT test gate is separate from interpreter execution; do not claim native binary qualification until it passes.
