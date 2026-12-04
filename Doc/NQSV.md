# NQSV — draft space-separated values profile

NQSV is a minimal tabular companion to NQONL. This initial profile uses one header row followed by one record per line, whitespace-separated scalar cells, optional double quotes with NQONL escapes, no commas. Header names must be unique nonempty strings; every data row must have the same width. UTF-8, LF or CRLF, no blank lines. Ordinary strings, booleans, null and finite binary64 numbers retain NQONL semantics. Quote ambiguous or multiword strings. No nesting, typed storage literals or multiline cells. Use NQONL for nested records.

```nqsv
id name active
1 Noqeri true
2 "Noqeri AI" false
```

Runtime/nqsv.mjs provides parseNqsvRow, stringifyNqsvRow and bounded async readNqsv. CLI: node Tools/nqsv.mjs check data.nqsv or to-jsonl data.nqsv. This draft is selected for NQNX training interoperability; it does not change CSV/TSV formats.

## Native NQSV v0.1.1
The native specification profile is exposed through `Lib/std/nqsv.noqeri`. `noqeri check data.nqsv` and `noqeri nqsv-check data.nqsv` validate the quoted string profile; `noqeri nqsv-convert csv nqsv INPUT OUTPUT` converts it. The existing JavaScript NQNX compatibility profile remains separate. See [NQSV-native.md](NQSV-native.md).

## Optional extended profile

See [NQSV-extended.md](NQSV-extended.md) for the shared FLWM typed text and packed binary specification. The original native CLI retains its minimal profile.
