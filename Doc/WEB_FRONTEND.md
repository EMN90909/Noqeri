# Noqeri Web frontend architecture

Noqeri Web combines three deliberately separate layers:

| Layer | Contract | Browser cost |
| --- | --- | --- |
| Native server | Noqeri routes, actions, sessions and database access | none in the browser |
| HTML-first view | Noqeri `view`/`route` blocks compiled to safe DOM code and prerendered HTML | only the view runtime when hydration is needed |
| WASM island | an explicitly imported local `.wasm` module attached to one `#id` | loaded only for that island |

This gives Noqeri the same useful shape as compiler-led component frameworks
and island-oriented static frameworks without making either JavaScript or a
Node package manager the application runtime. Native SSR remains the default;
client code is an enhancement boundary.

## A Noqeri + WASM page

```noqeri
import wasm "./search.wasm" as search
import js "./vendor/lenis.mjs" as lenis

route "/" {
    main {
        h1 { "Noqeri Web" }
        section id: "search-island" {
            p { "This content is server-rendered first." }
            input name: "query" placeholder: "Search" {}
        }
    }
}

island search on "#search-island" when visible

on.mount {
    lenis.start()
}
```

`import wasm` accepts only a local relative `.wasm` file. `island` accepts a
safe `#id` selector and either `when load` or `when visible`; visible islands
use `IntersectionObserver` when available. The build copies and validates the
module, emits a `__noqeri/manifest.json` deployment manifest, and preserves the
route's SSR HTML. The module is instantiated with no implicit imports.

The browser ABI is intentionally small:

- optional zero-argument `nq_init` runs after activation;
- optional zero-argument `nq_dispose` runs when the page is disposed;
- exported functions invoked through the controller must use the `nq_` prefix;
- controller calls accept at most eight finite numeric arguments and return a
  number or `undefined`.

The returned controller is available from the generated app object:

```js
const app = mount(document.querySelector('#app'))
await app.wasm.search.ready
const result = app.wasm.search.call('nq_score', 12)
```

WASM does not receive an unrestricted DOM handle. SSR markup and hydration are
owned by Noqeri, which prevents an island from silently replacing the page or
introducing an unsafe HTML sink. JavaScript remains explicit through
`import js`, with local files or entries resolved by `web.importmap.json`.

## Compiler pipeline

The compiler now has an explicit, testable browser code-generation path for
the scalar NIR subset:

```text
Noqeri source -> parser/type checker -> typed Noqeri NIR -> WASM module
```

```sh
noqeri wasm app.noqeri build/app.wasm
```

The direct backend supports scalar integers, booleans, `f64`, locals,
arithmetic, comparisons, direct Noqeri calls and returns. It rejects memory,
aggregates, host effects and unstructured control flow with diagnostics until
their linear-memory and structured-control ABI is qualified. This is a real
NIR-to-WASM path, not a JavaScript transpilation path.

## Build modes

```sh
# Native backend + typed server-side route handling.
noqeri web app app.noqeri

# Static/SSR view project with optional hydration and islands.
node Runtime/web-project.mjs examples/web_view dist

# The generated output contains HTML, CSS, ESM hydration code, local WASM,
# and __noqeri/manifest.json.
```

The view frontend and WASM backend are intentionally separate contracts:
native SSR and server work stay in the qualified native path, content can be
sent as HTML first, and only declared interactive or compute-heavy islands
cross into the browser. Full aggregate-memory lowering, structured control
flow, async browser imports and complete Stage-2 browser parity remain explicit
qualification work rather than hidden claims.
