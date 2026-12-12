# Noqeri Web production qualification

The web stack is qualified in dependency order. Each layer has a bounded
contract and must pass its unit, build, browser, sanitizer and sustained-load
tests before the next layer is promoted.

| Layer | Implemented in this revision | Qualification boundary |
| --- | --- | --- |
| Async runtime | `async_socket`, cancellation tokens, bounded task queue, graceful drain | callback cancellation is cooperative; socket adapters still own readiness |
| HTTP core | HTTP/1.1 keep-alive, buffered pipelined reads, request limits, health probes | native preview server still has its legacy view parser; HTTP/2 is not implied |
| Router/middleware | typed route parameters, middleware composition, bounded body stream | handlers must remain non-blocking or submit work to the task runtime |
| Auth | constant-time bearer checks plus HS256/RS256 JWT/JWKS allowlists and key rotation | JWKS refresh transport/OIDC token exchange must be supplied by the deployment |
| Pools | cancellation-aware bounded adapter-neutral pool | PostgreSQL, SQLite, MongoDB and NoeQLx factories must provide their own connection semantics |
| WASM frontend | direct scalar `NIR -> WASM`, native WASM islands, SSR-first output | aggregates, linear memory and structured control flow are rejected until qualified |
| Jobs/telemetry | retries, bounded background queue, OAuth PKCE URL/state helper, structured errors and spans | durable job storage and exporter transport are deployment adapters |

The browser motion regression is guarded by the native motion test: client
bundles no longer emit the native CSS stagger fallback alongside WAAPI, so the
timeline offset is emitted exactly once. Browser qualification therefore
checks the same 180 ms/240 ms values without a duplicate animation source.

The remaining production gates are deliberately visible: authenticated WebSocket
server framing, multipart streaming, Redis-backed distributed limits,
durable Postgres/NoeQLx pools, OIDC discovery/token exchange, OpenTelemetry
export, and cross-platform/load/fuzz/sanitizer matrices need live-provider
qualification rather than being represented by no-op stubs.
