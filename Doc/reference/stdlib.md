# Standard Library Reference (Noqeri v0.1.5.7)

Noqeri's standard library lives in `Lib/` and is resolved automatically via quoted imports (`import "std/json"`, `import "security/memory"`, `import "web/ui"`).

```noqeri
import "std/math"
import "std/result"

fn clamp_score(score: int): int {
    return nqClampInt(score, 0, 100)
}
```

Many low-level structures use caller-owned backing storage so freestanding code never performs hidden heap allocations.

---

## Core, Primitives & Error Handling

| Module | Import | Purpose |
| --- | --- | --- |
| Core | `import "std/core"` | Core scalar helpers, bounds, and foundational utilities |
| Int | `import "std/int"` | Integer parsing, formatting, and checked arithmetic |
| Math | `import "std/math"` | Allocation-free integer/float math (`nqAbsInt`, `nqClampInt`, `nqMinInt`, `nqMaxInt`, `nqLerpInt`, `nqPositiveMod`) |
| Numeric | `import "std/numeric"` | Numeric limits, clamping, and saturating/wrapping helpers |
| Compare | `import "std/compare"` | Ordering and comparison helpers |
| Bit | `import "std/bit"` | Bit counting, masks, shifts, and rotations |
| Endian | `import "std/endian"` | Big-endian / little-endian encoding and decoding |
| Varint | `import "std/varint"` | LEB128 / variable-length integer encoding |
| Result | `import "std/result"` | `Error`, `Result<T>`, `Outcome<T>`, and `error_init` |
| Option | `import "std/option"` | Explicit optional value wrappers |
| Status | `import "std/status"` | Low-level integer status codes |
| Native Outcome | `import "std/native_outcome"` | `Outcome<T>` wrappers for native file, HTTP, JSON, NoeSQL, and AI APIs |
| Error | `import "std/error"` | Error domain and diagnostic helpers |
| Validation | `import "std/validation"` | Input bounds and format validation |

## Strings, Text & Parsing

| Module | Import | Purpose |
| --- | --- | --- |
| String | `import "std/string"` | String inspection, slicing, and comparison |
| Text | `import "std/text"` | Text manipulation and formatting utilities |
| ASCII | `import "std/ascii"` | ASCII character classification and case conversion |
| UTF-8 | `import "std/utf8"` | `Utf8Iterator` scalar decoding with invalid-sequence detection |
| Unicode | `import "std/unicode"` | Unicode scalar properties |
| Format | `import "std/format"` | Bounded string formatting helpers |
| Lexer / Parser / Token | `import "std/lexer"`, `"std/parser"`, `"std/token"` | Reusable lexical and parser building blocks |
| Regex / Glob / Search | `import "std/regex"`, `"std/glob"`, `"std/search"` | Pattern matching, globbing, and substring search |

## Collections & Memory

| Module | Import | Purpose |
| --- | --- | --- |
| Collections | `import "std/collections"` | Unified collection utilities |
| List / Array / Slice | `import "std/list"`, `"std/array"`, `"std/slice"` | Caller-owned `List<T>`, array, and slice operations (`slice_i64`) |
| Map / Set / Pair / Tuple | `import "std/map"`, `"std/set"`, `"std/pair"`, `"std/tuple"` | Generic `Map<K,V>`, `Set<T>`, `Pair<A,B>`, plus `map_i64`, `set_i64`, `pair_i64` |
| Queue / Deque / Stack | `import "std/queue"`, `"std/deque"`, `"std/stack"` | Double-ended queues, FIFO queues, LIFO stacks (`queue_i64`, `stack_i64`) |
| Heap / Priority Queue | `import "std/heap"`, `"std/priority_queue"` | Binary `Heap<T>` and `PriorityQueue<T>` |
| Ring / Pool / Cache | `import "std/ring"`, `"std/pool"`, `"std/cache"` | Ring buffers, object pools, and bounded caches |
| Bitset / Bloom / Counter | `import "std/bitset"`, `"std/bloom"`, `"std/counter"` | Compact bitsets, Bloom filters, and frequency counters |
| Owned Collections | `import "std/owned_collections"`, `"std/owned_generic"` | Native owned collection ABI wrappers |
| Arena / Memory / Pointer | `import "std/arena"`, `"std/memory"`, `"std/pointer"` | Arena allocators, memory copy/zero, and pointer utilities |
| Security Memory | `import "security/memory"` | Leash-aware secure memory guards |
| Iterator / Range / Sort / Algorithm | `import "std/iterator"`, `"std/range"`, `"std/sort"`, `"std/algorithm"` | `Iterator<T>`, ranges, sorting, and sequence algorithms |

## Data Formats, Encoding & Cryptography

| Module | Import | Purpose |
| --- | --- | --- |
| JSON | `import "std/json"` | Streaming JSON tokenizer and value helpers |
| YAML / TOML / INI / CSV | `import "std/yaml"`, `"std/toml"`, `"std/ini"`, `"std/csv"` | Structured configuration and tabular data parsers |
| XML / HTML / Markdown | `import "std/xml"`, `"std/html"`, `"std/markdown"` | Markup parsing and safe HTML escaping |
| NQSV | `import "std/nqsv"` | Noqeri Structured Values format |
| Base64 / Hex / Binary / Encoding | `import "std/base64"`, `"std/hex"`, `"std/binary"`, `"std/encoding"` | Binary-to-text encodings |
| Buffer / Bytes | `import "std/buffer"`, `"std/bytes"` | Byte buffers and slice views |
| Compress / Archive | `import "std/compress"`, `"std/archive"` | Compression and archive primitives |
| Crypto / Hash / CRC / Adler / Checksum | `import "std/crypto"`, `"std/hash"`, `"std/crc"`, `"std/adler"`, `"std/checksum"` | Cryptographic primitives, hashing, CRC32, Adler-32 |
| UUID / SemVer / Version | `import "std/uuid"`, `"std/semver"`, `"std/version"` | UUID generation/parsing and semantic versioning |

## Filesystem, OS, Time & Concurrency

| Module | Import | Purpose |
| --- | --- | --- |
| File / FS / Path | `import "std/file"`, `"std/fs"`, `"std/path"` | File I/O, directory traversal (`fs_exists`, `fs_is_file`), and path manipulation |
| OS / Env / Process / Signal | `import "std/os"`, `"std/env"`, `"std/process"`, `"std/signal"` | Environment variables, child processes, and OS signals |
| IO / Log / Debug | `import "std/io"`, `"std/log"`, `"std/debug"` | Standard I/O, structured logging, and debug assertions |
| Time / Date / Calendar / Duration / Clock / Timezone | `import "std/time"`, `"std/date"`, `"std/calendar"`, `"std/duration"`, `"std/clock"`, `"std/timezone"` | Monotonic/wall clocks, durations, calendars, and timezones |
| Thread / Sync / Atomic / Channel | `import "std/thread"`, `"std/sync"`, `"std/atomic"`, `"std/channel"` | OS threads, mutexes, atomic ops, and typed channels |
| Task / Future / Event / Scheduler | `import "std/task"`, `"std/future"`, `"std/event"`, `"std/scheduler"` | Cooperative/async `Future<T>`, event loops, and task scheduling |
| Retry / Backoff / Rate | `import "std/retry"`, `"std/backoff"`, `"std/rate"` | Exponential backoff, retries, and rate limiters |
| Benchmark / Profile / Metrics | `import "std/benchmark"`, `"std/profile"`, `"std/metrics"` | Timing harnesses and runtime observability |
| Reflect | `import "std/reflect"` | Compile-time/metadata type inspection |

## Networking, Databases & Distributed

| Module | Import | Purpose |
| --- | --- | --- |
| Net / TCP / UDP / DNS / Async Socket | `import "std/net"`, `"std/tcp"`, `"std/udp"`, `"std/dns"`, `"std/async_socket"` | Socket primitives and DNS resolution |
| HTTP / WebSocket / TLS / MIME / URI / URL / QueryString | `import "std/http"`, `"std/websocket"`, `"std/tls"`, `"std/tls_client"`, `"std/mime"`, `"std/uri"`, `"std/url"`, `"std/querystring"` | HTTP status/headers, WebSockets, TLS clients, URL parsing |
| SQL / NoeSQL / Database / PostgREST / Redis Streams | `import "std/sql"`, `"std/noesql"`, `"std/database"`, `"std/postgrest"`, `"std/redis_streams"` | Relational SQL, NoeSQL, connection pools, and stream clients |
| PGAS | `import "std/pgas"`, `"std/pgas_rdma"`, `"std/pgas_replication"`, `"std/pgas_tls"` | Partitioned Global Address Space distributed memory |
| Registry | `import "std/registry"` | Package registry metadata client |

## Graphics, Web, AI & Testing

| Module | Import | Purpose |
| --- | --- | --- |
| Window / Render2D / Render3D / Framebuffer / GPU | `import "std/window"`, `"std/render2d"`, `"std/render2d_accel"`, `"std/render3d"`, `"std/render3d_accel"`, `"std/os_framebuffer"`, `"std/gpu_firmware"` | 2D/3D rendering, windowing, and GPU firmware |
| Web UI & Stack | `import "web/ui"`, `import "web/stack"` | Native web view components and full-stack helpers |
| AI Framework (experimental) | `import "ai/framework"`, `"ai/learn"`, `"ai/agent"`, `"ai/kernels"`, `"ai/native"` | Tensor autodiff, transformers, and matrix operations |
| Test Assertions | `import "std/test"`, `import "test/assert"` | Unit test assertions used by `noqeri test` |
