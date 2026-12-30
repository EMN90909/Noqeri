# Noqeri Web Architecture (`noqeri-web` & `noqeri.web.stack`)

Noqeri Web combines **Convention over Configuration (CoC)**, **Don't Repeat Yourself (DRY)** single-source schemas, **one-command CLI scaffolding**, and a **single official blessed stack** (`Lib/web/stack.noqeri` + `noqeri-web` + `NoeSQL`) compiled straight into native binaries with zero JavaScript runtime overhead.

---

## 1. End-to-End Request & Application Architecture

### Production Request Flow
```mermaid
flowchart LR
    UA["User Agent (Browser / Client)"] <-->|HTTPS| LB["Load Balancer"]
    LB <-->|HTTPS| GW["API Gateway / noqeri-web"]
    GW <-->|HTTPS| APP["Application Server (Compiled Noqeri Native)"]
    APP <-->|Cache Access| CACHE["In-Memory Store (CacheEntry)"]
    APP <-->|Data Persistence Transaction| DB["Persistence Layer (NoeSQL / SQLite)"]
```

### Noqeri MVC Flow
```mermaid
flowchart LR
    B["Browser"] -->|"Route Request"| R["Route Handler (app/routes/*.noqeri)"]
    R <-->|"Typed Structs & Queries"| M["Model & Schema (app/models/*.noeql + *.noqeri)"]
    M <-->|"Transactions & Migrations"| D["Database (NoeSQL / migrations/*.sql)"]
    R -->|"SSR Props"| V["Zero-JS View (app/views/*.noqeri)"]
    V -->|"HTML Response"| B
```

---

## 2. Strict File & Naming Conventions (CoC)

Creating a web project with `noqeri new <app> --web` enforces one canonical layout so developers and AI agents never guess folder structures or entry paths:

```text
<app>/
├── project.nqon             # profile = "web", entry = "app/routes/index.noqeri"
├── noqeri.lock              # deterministic lockfile
├── config/
│   └── stack.nqon           # single blessed stack: gateway, ssr, cache, persistence, queue, auth
├── app/
│   ├── models/              # <singular>.noeql (schema) + <singular>.noqeri (struct + validators)
│   ├── routes/              # <plural>.noqeri (REST + SSR route handlers)
│   └── views/               # <plural>.noqeri (zero-JS SSR components)
├── migrations/              # 0001_init.sql, 0002_create_<plural>.sql, ...
└── tests/                   # <plural>_test.noqeri (verifiable with `noqeri test`)
```

**Naming Convention:**
- Table / Route / View file: plural `snake_case` (e.g., `posts`, `app/routes/posts.noqeri`, `app/views/posts.noqeri`)
- Model struct / `.noeql` file: singular `PascalCase` struct (`Post`), singular `snake_case` file (`app/models/post.noqeri`, `app/models/post.noeql`)

---

## 3. Single-Source Schema & One-Command Scaffolding (DRY)

```bash
noqeri new blog --web
noqeri gen resource Post title:str body:text --dir=blog
```

From one field specification (`title:str body:text`), `noqeri gen resource` deterministically emits:
1. `app/models/post.noeql` — canonical `.noeql` table schema
2. `app/models/post.noqeri` — typed `struct Post`, `post_table()`, and `validate_post(record: Post): bool`
3. `migrations/0002_create_posts.sql` — idempotent SQL migration matching the `.noeql` columns
4. `app/routes/posts.noqeri` — `posts_index`, `posts_show`, `posts_create`, `posts_update`, `posts_delete`
5. `app/views/posts.noqeri` — zero-JS SSR `component PostPage(...)`
6. `tests/posts_test.noqeri` — verification test

Supported field types: `str`/`string`, `text`, `int`/`i64`, `bool`, `float`/`f64`.

---

## 4. Single Official Blessed Stack (`Lib/web/stack.noqeri`)

Instead of stitching competing micro-routers, caches, and ORMs together, `noqeri.web.stack` provides one canonical, compiler-checked contract:
- **Gateway & Responses:** `WebRequest`, `WebResponse`, `htmlResponse`, `cachedHtmlResponse`, `jsonResponse`, `nqonResponse`
- **In-Memory Cache:** `CacheEntry`, `cachePut`, `cacheMiss`
- **Auth & Sessions:** `AuthSession`, `verifySession`, `requireAuth`
- **Background Queue:** `QueueJob`, `enqueueJob`, `completeJob`
- **Zero-JS SSR UI:** `Lib/web/ui.noqeri` (`PageHeader`, `Card`, `TextField`, `Button`, `Badge`, `Notice`)
- **Machine-Readable SDK Reference:** [`Doc/WEB_SDK.nqonl`](../WEB_SDK.nqonl)
