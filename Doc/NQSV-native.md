# Noqeri NQSV v0.1.1

A native Noqeri implementation of a minimal UTF-8 tabular format. All core modules and conversion/validation algorithms are .noqeri. Python, Rust and POSIX C bindings are thin process adapters.

Use the compiler at [EMN90909/Noqeri](https://github.com/EMN90909/Noqeri).

```sh
noqeri check tests/conformance.noqeri
noqeri run tests/conformance.noqeri -O0
noqeri nqsv-check examples/basic.nqsv
noqeri nqsv-convert nqsv csv examples/basic.nqsv basic.csv
noqeri nqsv-convert csv nqsv basic.csv roundtrip.nqsv
```

The test program prints 0 on success. Native callers supply byte slices, capacities and profile flags; negative results indicate errors. The CLI enables quotes and uses string columns for conversion. Numeric tokens are validated lexically, not materialized as binary64. Current native conversion rejects multiline fields, nonrectangular rows and capacity overflow. The index provides byte offsets; callers own previous-row spans. Serialized sidecars, automatic parallel orchestration and the full typed conversion CLI remain unimplemented in the native port. SHA-256 requires the compiler crypto ABI. See SPEC.md.

Specification CC0-1.0 (LICENSE-SPEC); source and bindings 0BSD (LICENSE).

## Experimental extended-profile native entry points

`nqsv_extended_scan`, `nqsv_extended_integer`, `nqsv_extended_validate`, `nqsv_pack_bools`, `nqsv_unpack_bools` are available from the native bindings. The validator checks bounded str/bool/i8/i16/i32/u8/u16/u32 schemas, inheritance, defaults, dictionaries and integer deltas; it does not materialize decoded records, normalize escaped dictionary duplicates, decode floating-point types or replace the existing CLI. It rejects unsupported float schemas with -3. Limits: 1024 columns, 4096 tokens per line, caller-supplied byte buffer. Native bitmap functions match NQSVB001 LSB-first packing. The existing native CSV profile remains separate. Native build and tests must pass before claiming support.
