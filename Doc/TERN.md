# Tern native web framework

Tern is the companion Noqeri package for explicit native HTTP application
primitives. It lives at [EMN90909/tern](https://github.com/EMN90909/tern) and
is published as `noqeri/tern` in Nodules.

The package uses the native HTTP and WebSocket ABI and `.nqon` project
manifests. The portable C backend now emits the bounded socket runtime for
Tern's listen/accept/respond, request inspection, WebSocket upgrade, masked
frame receive, text send and close externs. It provides caller-owned route
storage, typed request/response records, middleware policy validation,
structured SEO / AEO / GEO metadata and a CSS-only motion profile. A Tern
application can be compiled into a single native executable with the SDK's
static-link option, without a Node.js runtime.

Tern intentionally does not claim full Axum parity until Noqeri's compiler and
runtime expose typed function values, an async executor, HTTP/2 and
callback-composed middleware. The portable ABI covers HTTP/1.1 and RFC 6455
WebSocket socket transport; TLS termination, HTTP/2 and production load
qualification remain deployment/runtime milestones rather than being
implemented with Node.js or browser JavaScript.
