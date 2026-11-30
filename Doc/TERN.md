# Tern native web framework

Tern is the companion Noqeri package for explicit native HTTP application
primitives. It lives at [EMN90909/tern](https://github.com/EMN90909/tern) and
is published as `noqeri/tern` in Nodules.

The package uses the existing native HTTP ABI and `.nqon` project manifests.
It provides caller-owned route storage, typed request/response records, native
listen/accept/respond bridges, middleware policy validation, structured SEO /
AEO / GEO metadata and a CSS-only motion profile. A Tern application can be
compiled into a single native executable with the SDK's static-link option.

Tern intentionally does not claim full Axum parity until Noqeri's compiler and
runtime expose typed function values, an async executor, HTTP/2, server-side
WebSocket upgrades and callback-composed middleware. These are tracked as
runtime/compiler milestones rather than implemented with Node.js or browser
JavaScript.
