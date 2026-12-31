# Native Noqeri web application structure

This page is the canonical map for how a Noqeri web application is divided
between native application/auth, dashboard pages, styles, frontend views and
backend routes.

## 1. Recommended application layout

For a web application with multiple operational areas, use:

```text
my-app/
├── project.nqon
├── noqeri.lock
├── config/
│   └── stack.nqon
├── app/
│   ├── auth/
│   │   ├── routes.noqeri
│   │   └── session.noqeri
│   ├── dashboard/
│   │   ├── routes.noqeri
│   │   └── views.noqeri
│   ├── frontend/
│   │   ├── home.noqeri
│   │   └── components.noqeri
│   ├── backend/
│   │   ├── routes.noqeri
│   │   └── services.noqeri
│   └── styles/
│       └── app.css
├── public/
│   ├── images/
│   ├── fonts/
│   └── vendor/
│       └── enhancement.mjs
├── migrations/
└── tests/
```

The names are conventions, not a hidden framework requirement. A smaller
project can use a single `app.noqeri` file, while a larger project should keep
route, view, authentication and styling responsibilities separated.

## 2. What each area does

### auth

Authentication routes handle sign-in/sign-out/account lifecycle. Session
creation, cookie policy, expiry and authorization checks belong here. Do not
put authentication secrets into views or browser JavaScript.

### dashboard

Dashboard routes and views contain authenticated application screens:
navigation, matters, reports, settings, documents and other private
workspaces. A dashboard route should verify the session before rendering
private data.

### frontend

The public/browser-facing page structure: landing pages, marketing pages,
public profiles, documentation and other non-authenticated views.

### backend

Server-side route handlers and services: validation, persistence, database
queries, file operations, external service calls and business rules. Backend
code is authoritative; browser enhancement code must not be treated as an
authorization boundary.

### styles

Keep application CSS here. Noqeri can emit a built-in `theme.css` and can
also consume a conventional external CSS asset. Put app-specific rules in
`styles/app.css` rather than embedding large styles in every route.

## 3. CSS assets

For a conventional application stylesheet, link or import the CSS through the
web project's asset contract rather than generating CSS from JavaScript.

A typical page shape is:

```html
<link rel="stylesheet" href="/assets/app.css">
```

For the native Noqeri web compiler, `style """ ... """` is also supported for
small one-file applications. Large applications should prefer a separate CSS
asset so the stylesheet can be reviewed, cached and versioned independently.

## 4. JavaScript assets and client enhancement

JavaScript is optional. The no-JavaScript path remains functional through
normal HTML forms and server rerendering.

When browser enhancement is useful, make the dependency explicit:

```noqeri
import js "./public/vendor/enhancement.mjs" as enhance

view {
    main id: "app" {
        h1 { "Server-rendered first" }
    }
}

on.mount {
    enhance.start("#app")
}
```

For external package-style names, use an explicit `web.importmap.json` that
maps the name to a reviewed local ESM file. Noqeri does not fetch or invent
third-party browser packages.

Use client enhancement for interaction and presentation only. Authentication,
authorization, persistence and security checks remain server-side.

## 5. Frontend/backend connection

The native server can serve the initial HTML and process normal POST forms:

```noqeri
route "/editor" {
    main {
        form on.submit {
            title = form.title
            body = form.body
        } {
            input name: "title" {}
            textarea name: "body" {}
            button type: "submit" { "Save" }
        }
    }
}
```

The equivalent browser-enhanced view may attach input/change handlers, but the
server form must remain the authoritative fallback.

## 6. Reusable UI

The first-party UI library is `Lib/web/ui.noqeri` and can be imported as:

```noqeri
import noqeri/ui as ui

route "/dashboard" {
    main {
        ui.PageHeader("Workspace", "Dashboard", "Recent activity")
        ui.TextField("Search", "q", "Search documents")
        ui.SubmitButton("Search")
    }
}
```

Reusable components should expose data through typed parameters rather than
reaching into application-global state.

## 7. Conditionals and repeated rendering

General Noqeri supports conditional and repeated control flow:

```noqeri
if authenticated {
    renderDashboard()
} else {
    renderLogin()
}

for item in documents {
    renderDocument(item)
}
```

These are core-language constructs. The current native client web compiler is
deliberately narrower: its qualified client subset is static route/view markup,
components, bounded local state and supported input/form events. Do not assume
that every general-language statement can be placed directly inside a browser
view until the web compiler qualifies it.

## 8. No-JavaScript document editor + review sidebar

A document editor can be fully functional with ordinary HTML forms and server
actions:

```noqeri
route "/editor" {
    main class: "editor-layout" {
        section {
            h1 { "Document editor" }

            form on.submit {
                title = form.title
                body = form.body
                category = form.category
                reviewed = form.reviewed
            } {
                input name: "title" type: "text" {}
                textarea name: "body" {}
                select name: "category" {
                    option value: "memo" { "Memo" }
                    option value: "report" { "Report" }
                }
                label {
                    input name: "reviewed" type: "checkbox" {}
                    span { "Reviewed" }
                }
                button type: "submit" { "Save document" }
            }
        }

        aside {
            h2 { "Review" }
            p { title }
            p { category }
            p { body }
        }
    }
}
```

A real application would normally split the editor form and review sidebar
into reusable view components and render a collection with the general
`for item in ...` construct in the server/template layer. The browser still
works with JavaScript disabled.

## 9. Email/password authentication status

**Noqeri does not currently provide a complete first-party email/password
account system.**

The existing native web authentication surface provides bounded development
authentication such as Basic/Bearer gates, session cookies and session expiry.
It does **not** currently provide all of the following as a verified built-in
account feature:

- user account registration and persistence;
- password hashing and password verification;
- password reset/change and rotation;
- account email verification;
- a complete login/logout credential route set;
- durable production account sessions;
- MFA or production RBAC/ABAC.

Applications must implement or integrate these pieces.

## 10. Required application auth flow

For an application that needs email/password accounts, the required
server-side flow is:

1. Registration validates and normalizes the email, validates password policy,
   hashes the password with a dedicated password-hashing algorithm/library,
   and stores only the hash plus account metadata.
2. Login looks up the account by normalized email, verifies the submitted
   password against the stored hash, creates a random server-side session
   identifier, stores the session, and returns an HTTP-only cookie.
3. Authenticated routes read and validate the session, check expiry/revocation,
   then authorize the requested resource.
4. Logout revokes the session and expires the cookie.
5. Password changes verify the current password, create a new hash, replace the
   stored verifier and revoke other active sessions as appropriate.

The password must never be stored directly, placed in a cookie, printed to
logs, embedded in browser code or used as a long-lived bearer token.

A reference route shape is:

```text
POST /auth/register  -> validate -> hash password -> insert account
POST /auth/login     -> lookup -> verify hash -> create session -> Set-Cookie
POST /auth/logout    -> revoke session -> expire cookie
GET  /auth/me        -> validate session -> return current account
POST /auth/password  -> verify current hash -> replace hash -> revoke sessions
```

Noqeri currently leaves the password-hashing implementation and durable account
store to the application or an integrated authentication provider. This is
intentional rather than an undocumented security guarantee.

## 11. Security boundary

The browser is an untrusted client. A correct application keeps:

```text
Browser
  |
  | HTTPS
  v
Auth route -> session store -> authorization
  |
  +-> backend business rules -> database/files/external services
  |
  +-> SSR HTML
       ^
       |
   optional JS enhancement
```

Never rely on hidden dashboard links, disabled form controls or client-side
state for authorization. The backend must re-check the authenticated
principal and authorization policy for every protected operation.
