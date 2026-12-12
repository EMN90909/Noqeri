# Hosted library providers and qualification

The portable Noqeri libraries keep their existing package entry points. Hosted
modules use explicit native FFI; they are not silently substituted for the
portable algorithms. Import the relevant repository's `src/provider.noqeri`
and link its native source and maintained system libraries.

## Build

From the checked-out library repository, with the Noqeri SDK on PATH:

```sh
noqeri build-exe tests/provider_smoke.noqeri ./provider-test --backend=llvm --dynamic -O3 --link native/provider.c -lz -lzstd
```

The example is for compression. Use the provider source and link arguments below.
The C compatibility backend is independently qualified with `--backend=c`.

| Repository | Native source | Link flags | Implemented contract |
|---|---|---|---|
| noqeri-compress | native/provider.c | -lz -lzstd | raw DEFLATE, gzip, zlib and Zstandard one-shot codecs |
| noqeri-crypto | native/provider.c | -lcrypto | OpenSSL RNG, SHA-256, HMAC-SHA256, equality and cleanse |
| noqeri-rand | native/provider.c | -lcrypto | provider-backed secure bytes |
| noqeri-sqlite | native/provider.c | -lsqlite3 | file-backed SQLite, prepared statements, transactions, WAL settings |
| noqeri-net | native/provider.c | -lcurl -lpthread | POSIX UDP and DNS, raw TCP and verified TLS via libcurl connect-only |
| noqeri-http | native/provider.c | -lcurl -lpthread | bounded HTTP/HTTPS client with reusable connection cache |
| noqeri-regex | native/provider.cpp | -lre2 -lstdc++ | compiled UTF-8 RE2 matching/search |
| noqeri-time | native/provider.c | -licui18n -licuuc | IANA timezone offset and blocking sleep |
| noqeri-log | native/provider.c | none | synchronized console and append-file sinks; NDJSON in src/structured.noqeri |

These examples are Linux hosted build contracts. Use the package manager's
development headers and security-supported versions. Native provider integration
is qualified on Ubuntu; do not infer Windows/macOS or freestanding support from
Linux results. The optional providers add system-library dependencies and are not
pure-Noqeri algorithms. The portable library modules remain separate.

## Safety and behavior

- Explicit pointer/length FFI requires valid, appropriately aligned caller-owned
  buffers. No implicit allocation ownership transfers. Do not reuse stale handles;
  close/finalize once and synchronize against concurrent close.
- Crypto uses the maintained OpenSSL provider for security-sensitive operations;
  the old deterministic PRNG functions remain for tests and simulation only.
- SQLite requires bound values for untrusted input; a SQL statement is not an
  authorization policy. WAL settings and clean reopen tests are not a crash/power
  failure qualification.
- Network and HTTP clients verify certificates and hostnames. No automatic
  redirects, no proxy by default. Callers must enforce destination policy for
  untrusted URLs. Connection reads/writes can be partial. DNS is blocking.
- The portable HTTP parser accepts one bounded complete HTTP/1.x request, rejects
  ambiguous lengths, validates strict chunked framing, and rejects chunk extensions
  and nonempty trailers rather than guessing their meaning. The hosted HTTP
  client relies on libcurl for response framing. Full async server/pipelining
  support is not claimed.
- The regex provider has bounded compile memory, UTF-8 and non-backtracking
  semantics; byte offsets are not grapheme offsets. The portable legacy regex
  engine retains its narrower syntax.
- Compression is bounded one-shot encoding/decoding, not a streaming codec API.
  Discard output after a native codec error. The portable RLE aliases are not
  RFC 1951 DEFLATE.
- Structured log output is one escaped UTF-8 NDJSON event. File sink flush is not
  an fsync guarantee. Never log secret material.
- Timezone offsets use ICU's timezone database; sleep blocks the calling thread.
  Async timers and scheduling belong to the runtime.
- The portable compiler's internal record-argument support is bounded and copies
  checked record layouts. Arbitrary aggregate C ABI parameters and record returns
  are not qualified by this change.

## Qualification

The workflows in this repository retain separate evidence:
`ecosystem-native-parity.yml`, `ecosystem-native-providers.yml`,
`ecosystem-host-api.yml`, `ecosystem-sync-stress.yml`,
`ecosystem-cross-platform.yml`, `ecosystem-fuzz.yml`, and
`ecosystem-benchmark.yml`. The hosted provider repositories also invoke the
reusable provider workflow when their native code or tests change.

A green smoke or corpus run is not a blanket production certification. Before
publishing immutable package versions, verify archive contents, native dependency
metadata, security updates, OS/architecture compatibility and the registry's
publishing workflow. Do not overwrite existing 1.1.0 releases.
