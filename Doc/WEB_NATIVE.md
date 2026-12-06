# Noqeri Web — native, zero-JavaScript mode

## Short build and hosting commands

The native web tool exposes short commands so the same source can be used on a
laptop, a VPS, a container, or a cloud web service:

```sh
noqeri web frontend app.noqeri dist       # static frontend
noqeri web app app.noqeri                 # full-stack app
noqeri web backend app.noqeri             # backend-oriented alias
noqeri web build-app app.noqeri dist-app  # application frontend manifest
```

`app` and `backend` are aliases for the native server-rendered full-stack
path. The server uses `127.0.0.1:8080` locally. If no port argument is given,
it reads the hosting platform's `PORT` environment variable. For a VPS or
cloud ingress, use:

```sh
NOQERI_WEB_HOST=0.0.0.0 PORT=8080 noqeri web app app.noqeri
```

`NOQERI_WEB_HOST` accepts `localhost` or an IPv4 address and defaults to the
safe loopback address. Put public TLS, certificates, reverse-proxy headers,
process supervision and network policy at the deployment ingress. The native
preview server is intentionally not a complete public edge proxy.

**Native frontends.** [WEB_NATIVE_ACTIONS.md](WEB_NATIVE_ACTIONS.md) documents the standalone `noqeri-web serve-app` path for JavaScript-free server-rendered buttons, forms, session state and durable key/value data. The compiler now has two explicit output contracts: `frontend web` for browser sites and `frontend application` / `noqeri-web build-app` for an application frontend bundle with a native app manifest.


The Noqeri web framework now has a **separate compiled native static mode**. A Noqeri source file describes pages, themes, and reusable UI components. The standalone `noqeri-web` program compiles them directly to static HTML/CSS; **neither building nor viewing these pages requires Node.js, npm, JavaScript, or a JavaScript engine**. The optional preview HTTP server is implemented natively, without Node.

## One-file websites (frontend + backend + CSS)

A native Noqeri web app can now live in **one** `.noqeri` file. The
`route` body defines the HTML frontend, `form on.submit` contains
server-side actions, and a multiline `style """ ... """` declaration
provides CSS. The existing `theme`, `database` and `query`
declarations can live alongside them. No separate HTML, CSS, Node or
JavaScript source files are required for the server-rendered path.

```noqeri
let greeting = "Hello!"
style """
.hero { max-width: 40rem; margin: auto; padding: 2rem; }
@media (max-width: 600px) { .hero { padding: 1rem; } }
"""

route "/" {
    main class: "hero" {
        h1 { greeting }
        form on.submit {
            validate(message, 2, 64)
            greeting = form.message
        } {
            input name: "message" {}
            button type: "submit" { "Save" }
        }
    }
}
```

```sh
# Run the app from its source file, including server-side form handling:
./build/noqeri-web serve-app examples/native_web_single_file.noqeri 8080

# Or compile it into a self-contained native server binary (POSIX):
./build/noqeri-web compile examples/native_web_single_file.noqeri ./my-web-app
./my-web-app 8080

# For pages without server actions, output static HTML/CSS:
./build/noqeri-web build examples/native_web_single_file_static.noqeri dist/one-file

# Build the same source as an application frontend:
./build/noqeri-web build-app examples/native_web_single_file.noqeri dist/app
```

The former directory input (`project/main.noqeri`) still works. Custom
CSS is appended after Noqeri's theme stylesheet, so selectors can override
theme defaults. The raw multiline style is limited to 64 KiB, written as
a **same-origin external CSS asset**, and subject to the existing Content
Security Policy. This is a web-framework syntax feature, not a change to
the general-purpose Noqeri language grammar. Server actions are currently
restricted to the supported native form/mutation subset; this is **not**
an arbitrary server-function runtime.

## Compile and run

Build the native compiler once with an available C++17 toolchain and CMake:

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --target noqeri-web
ctest --test-dir build -R noqeri-native-web --output-on-failure

./build/noqeri-web build examples/native_web_static dist/native
./build/noqeri-web serve dist/native 8080
# Visit http://127.0.0.1:8080/
```

To serve production static assets, upload `dist/native` to a static hosting provider. No continuous Noqeri runtime process is required for static deployment. Native preview serving is **currently POSIX-only**, binds to loopback 127.0.0.1, and is not hardened as a public-facing production server.

For application authors:

```noqeri
import noqeri/ui as ui
const message = "No JavaScript"

theme { primary: "#304ac0" radius: 12 }

route "/" {
    main class: "nq-page" {
        ui.Heading(message)
        a href: "/about" { "About" }
    }
}
route "/about" { ui.Card("About", "Native static HTML + CSS") }
```

The compiler renders `index.html`, `about/index.html`, `theme.css` and optionally `404.html` if a fallback `view` is specified. With `navigation { transitions: true prefetch: true }`, ordinary links receive browser-native View Transitions and document prefetch hints without JavaScript. Browsers without View Transitions use ordinary navigation. The application target additionally emits `noqeri-application.json` and marks the HTML as an application frontend for a native window/WebView host.

**Supported native subset:** static `route`, `view`, `theme`, `component`, `import noqeri/ui as ui`, constant `let`/`const`, HTML elements/attributes and static concatenation. Rendering compiles expressions from literals, known constants, and component arguments. The native compiler escapes HTML text and attributes; disallows script elements, event callbacks, foreign JS imports, unsafe URL schemes, and unknown symbols; checks fixed route paths and theme tokens. It fails closed rather than silently generating JavaScript.

**Limitations:** The no-JavaScript browser path supports CSS motion, scroll-driven animation, document View Transitions, prefetch hints, native forms and server rerendering. It cannot fetch arbitrary page fragments into an existing document or maintain WebSocket/client state without browser client code. `build-client` and `NOQERI_WEB_REACTIVE=1` provide that optional reactive layer with bounded loads, subscriptions, hydration, in-place routing and View Transitions. The application frontend manifest is a stable host contract; platform window/WebView adapters remain target-specific.

The native compiler is a **C++ bootstrap implementation**, using Noqeri view syntax and Noqeri-authored UI definitions, not a completely self-hosted language compiler. The web standards **HTML and CSS are still required for normal browsers**; web-page rendering cannot bypass those standards without replacing the browser. It is independent of **Node.js and JavaScript**, not independent of operating systems, browsers or HTML/CSS.

For projects requiring browser reactivity, see [WEB_FRAMEWORK.md](WEB_FRAMEWORK.md) and [WEB_VIEWS_V1.md](WEB_VIEWS_V1.md).
