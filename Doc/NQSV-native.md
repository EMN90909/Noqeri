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

`nqsv_extended_scan`, `nqsv_extended_integer`, `nqsv_extended_validate`, `nqsv_pack_bools`, `nqsv_unpack_bools` are available from the native bindings. The validator checks bounded str/bool/i8/i16/i32/u8/u16/u32 schemas, inheritance, defaults, dictionaries and integer deltas; it does not normalize escaped dictionary duplicates, decode floating-point types or replace the existing CLI. `nqsv_extended_read_row` materializes a selected row into caller-owned arrays (integer and boolean values, type and null status, resolved string/name byte spans); `nqsv_extended_decode_string` decodes JSON-style escapes and Unicode surrogate pairs to UTF-8. Row selection validates and scans the complete source, not a disk index. State codes: 1 integer, 2 string or boolean, 3 null. Kind codes: 7 str, 8 bool, 9 u8, 10 u16, 11 u32, 12 i8, 13 i16, 14 i32. String spans refer to the immutable input. It rejects unsupported float schemas with -3. Limits: 1024 columns, 4096 tokens per line, caller-supplied byte buffer. Native bitmap functions match NQSVB001 LSB-first packing. The existing native CSV profile remains separate. Native build and tests must pass before claiming support.

## Compact NQSV and CSV interoperability
The automatic check accepts missing trailing cells after a complete first row; CSV/TSV checks require rectangular records. The strict `nqsv_check` library API remains unchanged. Use `noqeri nqsv-convert nqsv csv input.nqsv output.csv --bool-column=3` and `noqeri nqsv-convert csv nqsv output.csv input.nqsv --bool-column=3 --compact` for the example in `examples/nqsv`. Boolean selection is explicit and one-based; other columns retain their exact lexical values. The default conversion expands inherited cells; compact output is opt-in. File and field capacity limits still apply.

The ASCII validation fast path counts fields and rows without materializing data-row spans; quoted, non-ASCII and CR-containing files restart on the reference path. Native AOT benchmarks compare identical 327,660-row workloads and report executable sizes; compilation is excluded, process startup is included.

Compact conversion with an explicitly selected Boolean column retains that column in every row (the omitted suffix begins after it).

## Native acceleration
The compiler CLI validates ordinary NQSV/CSV/TSV directly using a mapped immutable file and runtime ISA dispatch (AVX2, AVX512BW with OS checks, AArch64 NEON, scalar fallback). Large inputs use the existing Compute worker pool for independent row-width validation; no row materialization or input-sized heap allocation. Borrowed field spans are internal and mapping-scoped; escaped quotes require decoding. Extended schema validation and conversion still use the bounded Noqeri reference CLI. Concurrent mutation/truncation of mapped input is unsupported. This C++ bootstrap ABI is not a claim of Leash checking of C++ or full direct LLVM lowering. The separate pure Noqeri AOT benchmark uses the compiler LLVM toolchain, Etch specialization and static Loom link.

## Native materialization and typed conversion
The host validator now supports typed strings, booleans, bounded integers, finite f32/f64, nullable cells, dictionaries, defaults, integer deltas and block resets. Ordinary row materialization decodes explicit cells on the Compute pool in bounded batches and resolves inheritance in order. Typed stateful rows remain sequential. Typed CSV/TSV conversion rejects nulls and embedded line breaks rather than losing information; typed-to-NQSV conversion is unsupported. Native conversion uses a temporary sibling output and publishes only on successful completion. The accelerated host implementation remains C++ and is not itself Leash-proven; the Noqeri AOT scanner and typed reference have independent safe-mode gates.

## Comparative performance qualification
The comparison harness parses the same one-million-row ASCII string dataset as CSV, or equivalent compact NQSV, and checks both row count and aggregate decoded field byte length. Rust csv, Arrow CSV, DuckDB and Python csv participate. Each reported trial includes a fresh process, parsing, field consumption and I/O; threads and actual input sizes are reported. This is not a general parser speed ranking. ARM64 and x86-64 runner jobs also build, execute and measure stripped/static binaries independently.

The explicit native byte-slice ABI exports `nqsv_aot_validate_bytes` and `nqsv_aot_convert_bytes` from safe-mode checked Noqeri code built through LLVM/Etch. The host's optional `check-aot` command runs the compiled Noqeri parser in the same static executable; no interpreter or subprocess. The conversion export uses caller-owned nonoverlapping buffers. Extended float support and streaming file conversion remain available via the native host, not the pure Noqeri AOT exports. C++/OS boundary safety is not proven by Leash.
