# NQSV: optional typed and packed profiles (FLWM interoperability)
 
NQSV remains UTF-8 scalar-separated text. The legacy first row is a unique nonempty string header; all following rows have that width and use existing scalar inference. No directives or typing are needed in legacy files. The initial unquoted `@schema` directive is reserved for the extended profile. Quote a legacy first header field named @schema to disambiguate.

## Typed profile

```nqsv
@schema id:u32 name:str active:bool country:str
@inherit country

1 James 1 Kenya
2 John 1
3 Mary 0
4 Jane 1
```

Schema fields are unique ASCII identifiers followed by a colon and type. Supported types are str, bool, u8/u16/u32, i8/i16/i32, f32/f64. A suffix ? permits explicit null. Integers are checked against their declared ranges; f32 rounds to IEEE binary32 and overflow is rejected. Boolean accepts unquoted 0/1/true/false. String values use existing NQSV scalar rules; quote strings that would otherwise be numeric, boolean, null or reserved tokens. Typed tokens must be separated by spaces/tabs. LF and CRLF supported; the final LF is optional. Blank lines are allowed only in typed files after the schema. All metadata precedes the first data row or block.

| Directive | Meaning |
| --- | --- |
| @inherit column ... | omitted trailing cell or unquoted ~ uses previous decoded value |
| @default column scalar | omitted cell uses default if no inherited value is available |
| @dict column scalar ... | declare unique string values; unquoted $0, $1 etc refer to zero-based entries |
| @delta column ... | integer column may use ~+N or ~-N relative to preceding decoded integer |
| @block | reset prior-row state; next row cannot inherit or delta from the previous block |

Each directive is optional. Dictionary declarations are per string column; references outside a declared dictionary are ordinary strings under scalar rules. For dictionary columns, out-of-range canonical references are errors. An explicit value overrides inheritance and defaults; an explicit null is a real value for nullable columns. Missing required cells, too many cells, duplicate directives for a column, unknown directives/columns, invalid types, integer overflows and unresolved first-row or block deltas are errors. For middle cells use ~; trailing cells may be omitted. Quote ~, $0 or a leading @ token to represent literal strings where those would be interpreted as controls. Defaults are literal, not dictionary or delta references. A block may use defaults but has no previous-row state.

```nqsv
@schema id:u32 name:str active:bool country:str
@delta id
@dict country Kenya Uganda
@inherit country
@default active 1
1 James ~ $0
~+1 John 0
@block
10 Mary ~ $1
~+2 Jane 1
```

## Runtime

`readNqsv(byteChunks, options)` yields decoded objects and validates records incrementally. It bounds line length, record count and typed metadata bytes. The existing Python dataset bridge uses this reader without modification.

`createNqsvIndex(bytes, {stride:128})` validates the supplied byte array once and creates an opt-in in-memory index with periodic decoder checkpoints. Its zero-based `row(i)` seeks to the nearest checkpoint and replays records; `block(i)` returns a synchronous iterator over an explicit block (or the initial implicit block). `rowCount` and `blockCount` report counts. The index owns a byte copy and is not a disk-backed index; block iterators have independent state and may be decoded separately. The text index does not schedule worker threads. The separate packed profile below supports worker decoding. Explicit block boundaries are independent given the same schema and dictionaries. The stream reader does not require an index.

Existing scalar row helpers are unchanged. See the packed profile below for the optional storage implementation. The Noqeri standard library includes a separate native typed validation entry point; full native decoding parity remains a qualification requirement.

## Automatic writer and NQSVB001

`compressNqsv(rows, schema, options)` emits typed text with optional automatic inheritance, defaults, dictionary candidates, integer delta references and periodic @block. Schema is an array of {name,type,nullable?}; all input rows are validated. This reference writer materializes rows to select metadata; it is not a streaming compressor.

Packed NQSV is a separate optional .nqsvb profile. Little-endian file: eight ASCII bytes NQSVB001, u32 schema byte count, UTF-8 JSON schema array, then zero or more frames: u32 payload byte count followed by payload. Payload: u32 positive row count, then each column in schema order. Nullable columns begin with ceil(rows/8) validity bytes (LSB first, 1=present). Bool uses ceil(rows/8) value bytes (LSB first). Integer/floating columns use declared width and little endian; null slots are zero on write. String columns store each row as u32 UTF-8 byte count plus bytes; null slots have zero length. Max 65536 rows and 64 MiB payload per block; 1 MiB schema. Binary values use no text inheritance or dictionary state: each frame decodes independently. No entropy compression or checksum in this experimental profile.

`writePackedNqsv(path, iterable, schema)` writes bounded row groups atomically; `readPackedNqsv(path)` streams rows. `buildPackedIndex(path)` writes a fixed-entry .idx sidecar, opened with `openPackedIndex(path)` for disk binary search by row and block. Header NQSVIDX1, 32-byte SHA-256 fingerprint of schema and file stat identity, u64 block count, u64 row count, 8 reserved bytes. Entry: u64 first row, u64 frame offset, u32 payload length, u32 row count. All little endian. The source must be immutable; fingerprint detects ordinary modification/replacement but is not a cryptographic authentication of data or index. Index is machine/file-identity local; rebuild after copying. `readPackedParallel(path,{workers:4})` uses actual worker threads in bounded batches and preserves row order; worker startup per block is intentionally a baseline, not a throughput claim.

Commands:
    
    node nqsv-tool.mjs compress input.nqsv compressed.nqsv schema.json
    node nqsv-tool.mjs pack input.nqsv data.nqsvb schema.json
    node nqsv-tool.mjs index data.nqsvb
    node nqsv-tool.mjs decode data.nqsvb
    node nqsv-tool.mjs parallel data.nqsvb
    python python/nqsv_benchmark.py 20000

Benchmark reports actual bytes, median of three end-to-end materializations, and rows/sec for the same records across CSV, JSONL, Parquet/Zstd, plain/compressed NQSV and NQSVB. Includes process startup, Python JSON bridge and worker creation; not a native parser-only comparison.
