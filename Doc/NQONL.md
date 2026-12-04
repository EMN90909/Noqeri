# NQONL — Noqeri Object Notation Lines

NQONL (.nqonl) is the streaming counterpart of NQON, analogous to JSON Lines. Each physical line holds exactly one complete NQON value. Objects use explicit braces (unlike implicit top-level NQON documents); arrays, strings, finite numbers, booleans and null are also valid.

```nqonl
{id = 1 text = "Hello world"}
{id = 2 tags = [train validation] active = true}
{id = 3 text = "first\nsecond"}
```

UTF-8, no BOM. LF separates records; CRLF is accepted; the final LF is optional for readers and mandatory for writers. Empty streams are valid; blank lines, comments, raw control characters inside strings, duplicate keys, unpaired surrogates and nonfinite numbers are rejected. Newlines in strings must be escaped. Nesting is limited to 32 arrays/objects; the default max line size is 1 MiB excluding LF/CRLF. Readers can set a byte and record limit. Numbers use NQON finite binary64 semantics; use quoted strings for exact large integers. The compact writer preserves object iteration order and uses NQON assignment syntax, no commas, explicit object braces and one terminating LF per record. This is deterministic for a given ordered value, not a cryptographic canonicalization. No executable content.

JavaScript APIs in Runtime/nqonl.mjs: parseNqonlRecord, stringifyNqonlRecord, async readNqonl(byteChunks), async writeNqonl(values). A streaming consumer can process records before EOF; earlier records are not rolled back on a later error.

```sh
node Tools/nqonl.mjs check data.nqonl
node Tools/nqonl.mjs from-jsonl data.jsonl > data.nqonl
node Tools/nqonl.mjs to-jsonl data.nqonl > data.jsonl
node Tools/nqonl.mjs format data.nqonl > canonical.nqonl
node --test tests/nqonl.test.mjs
```

JSONL conversion uses the host JSON parser (duplicate JSON input keys follow JSON.parse behavior). NQONL is independent of the compiler; the JS reference is implemented here. Native C++ and pure Noqeri streaming APIs are not yet supplied. See [NQON](NQON.md) and [NQNX](NQNX.md).
