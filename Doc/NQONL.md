# NQONL — Noqeri Object Notation Lines

NQONL (.nqonl) is one NQON value per physical UTF-8 line. It is a data format, not code. Nonempty top-level objects omit braces; nested objects retain braces. Equals assigns fields; spaces separate values. No commas are needed.

```nqonl
id=1 text="Hello world"
id=2 tags=[train validation] active=true
tensor=attention.q dtype=f16 shape=[4096 4096] layout=row-major
request=read file=weights.bin offset=@u64[0x1000] length=@u32[4096]
```

(The last record describes data; it does not perform I/O.)

## Optional quotes and type identity

```nqonl
id=2 name="Noqeri AI" active=true
id=1 name=Noqeri active=true tags=[ai native]
id=3 value="true" enabled=true
```

Double quotes always denote a string, even when the contents look like another type. Unquoted simple strings such as Noqeri and native remain strings; unquoted true, false and null are boolean/null values, and decimal numbers are numbers. Quote multiword text, empty strings, literal strings that match a number, boolean, null or typed-literal syntax, and text with structural delimiters or comment markers. Escape quotes, backslashes and line breaks using the NQON string escapes.

| Input | Decoded value |
|---|---|
| name=Noqeri | String Noqeri |
| name="Noqeri AI" | String Noqeri AI |
| value="true" | String true |
| enabled=true | Boolean true |
| count=42 | Number 42 |
| count="42" | String 42 |
| value=null | Null |
| value="null" | String null |
| value="" | Empty string |
| value="@u8[255]" | Ordinary string, not a typed integer |

Optional quotes are accepted for any string, including name="Noqeri". Canonical formatting removes only redundant quotes and retains those necessary to preserve type and content. This is semantic round-trip preservation, not verbatim preservation of original spelling. Each record occupies its own line; unquoted multiword strings are not inferred.

## Exact storage notation

Ordinary numbers remain finite binary64. Explicit literals preserve exact representation and reject out-of-range values:

| Syntax | Meaning |
|---|---|
| @u64[0xffffffffffffffff] | Unsigned 64-bit integer, exact |
| @i4[-8] | Signed 4-bit integer |
| @f16[0x3c00] | IEEE binary16 raw bits (1.0) |
| @bf16[0x3f80] | bfloat16 raw bits (1.0) |
| @f32[0x3f800000] | IEEE binary32 raw bits (1.0) |
| @f64[0x3ff0000000000000] | IEEE binary64 raw bits (1.0) |
| @bytes[deadbeef] | Four raw bytes, listed in order |

Integer types i/u4,8,16,32,64 accept signed decimal or 0x hex, with exact range validation. Writers normalize integers to decimal, float bits and bytes to lowercase hex. IEEE bit literals preserve all bit patterns (including NaN payloads); they are not ordinary numeric values. Endianness, alignment and offsets are application metadata, not implicit side effects. Example: endian=le align=64 offset=@u64[4096]. NQONL never follows a path, dereferences an address or executes a record.

Ordinary 0xff remains a string for compatibility. Explicit types use @type[...] to avoid silently reinterpreting old bare strings. An empty object is {}; scalar values and arrays remain valid records. The previous braced, spaced syntax is accepted, and the legacy writer is available via {style:'legacy'} (ordinary values only).

UTF-8, no BOM. LF separates records; CRLF accepted; final LF optional for readers, required for writers. Empty streams valid; blank lines, comments, raw string control characters, duplicate keys, unpaired surrogates and ordinary nonfinite numbers rejected. Max depth 32, default line size 1 MiB. Limits configurable. Compact writer preserves object iteration order, not a cryptographic canonicalization.

## APIs and conversion

Runtime/nqonl.mjs exports parseNqonlRecord, stringifyNqonlRecord, readNqonl, writeNqonl, typedNqonl and NqonlTyped. Exact integers expose asBigInt(), bytes expose asBytes(); float values retain raw bits. JSONL projection of a typed value is an object with "$nqonl" and "value" string fields. JSONL import treats it as an ordinary object, not a typed literal; no automatic magic-key coercion. JSON input duplicates follow JSON.parse behavior.

```sh
node Tools/nqonl.mjs check data.nqonl
node Tools/nqonl.mjs from-jsonl data.jsonl > data.nqonl
node Tools/nqonl.mjs to-jsonl data.nqonl > data.jsonl
node Tools/nqonl.mjs format data.nqonl > canonical.nqonl
node --test tests/nqonl.test.mjs
```

The reference is JavaScript, independent of the compiler. Native C++ and pure Noqeri streaming APIs are not yet supplied. See [NQON](NQON.md) and [NQNX](specifications/NQNX.md).
