# Web production performance

The native static renderer remains Node-free. The generated browser view build fingerprints eligible leaf assets (SHA-256), validates immutable names in the native preview server, precompresses text and WASM, uses keyed DOM reconciliation via data_noqeri_key, memoizes compiler-proven pure subtrees, and skips SSR hydration for literal subtrees with matching markers.

Generated multi-route projects without WASM islands emit lazy route modules by default; they share live state through ESM. Explicit authored HTML and WASM island projects retain the previous entry path. The optional build-time optimizer is enabled by NOQERI_WEB_ESBUILD=/absolute/path/to/esbuild (CI pins 0.25.12). It bundles, minifies, tree-shakes and splits ESM for the supported generated module graph. Explicit external JS/import maps and WASM islands keep the original output. No runtime npm dependency is introduced.

Static generated pages prune unused compiler-owned theme selectors. For interactive prerendered pages set NOQERI_WEB_CRITICAL_CSS=1 to extract the route's compiler-owned theme CSS and defer its complete stylesheet; authored CSS is never unsafely pruned. A no-script fallback includes the full stylesheet. This is conservative SSR class extraction, not a viewport-measured general critical CSS engine.

Native static HTTP/1.1 uses bounded workers, complete header framing, 2-second deadlines and at most 100 requests per persistent connection. It does not implement HTTP/2 or QUIC itself. Public edge protocol negotiation belongs to Tern's TLS deployment configuration.

Keep original and fingerprinted assets across rolling deployments until clients no longer reference old builds. Build into a trusted output directory. Production Lighthouse and sustained load testing are separate from these correctness gates.
