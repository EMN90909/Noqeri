# Maintenance Cycle 11: Native Zero-JS Web Server Performance & Concurrency

## 1. Architectural Bottlenecks Resolved
1. **Multi-Core `SO_REUSEPORT` Reactor Scaling** (`Compiler/bootstrap/web_native_app.hpp`):
   - Default `reactorCount` on Linux (`SO_REUSEPORT`) scaled from `1` to `min(4, std::thread::hardware_concurrency())` (while preserving `NOQERI_WEB_REACTORS` override).
2. **Decoupled Persistent Storage (`savePersisted`)** (`Compiler/bootstrap/web_native_app.hpp`):
   - Added `persistGuard` and monotonic `persistVersion` / `flushedPersistVersion` counters so `savePersisted()` (`open`/`write`/`fsync`/`rename`/`fsync(dir)`) runs outside `stateGuard`, preventing disk `fsync()` from blocking concurrent GETs and non-persisting POSTs.
3. **Zero-Session Fast Path for Static Public GETs** (`Compiler/bootstrap/web_native_app.hpp`):
   - GET requests to routes without actions, `mutableState`, or authentication no longer acquire `stateGuard` to allocate sessions or emit `Set-Cookie: _nq_sid=...` headers.
4. **Route-Specific HTML Caching** (`Compiler/bootstrap/web_native_app.hpp`):
   - `appReply()` now accepts route-specific `cacheControl`. Static public HTML routes (no session, no auth, no DB queries/persistent state) emit `Cache-Control: public, max-age=60`, while personalized/CSRF/session routes retain `Cache-Control: no-store`.
5. **Event-Driven Non-Blocking `EPOLLOUT` Socket Writes** (`Compiler/bootstrap/web_native_app.hpp`):
   - Added `writePending`, `writeOffset`, and `closeAfterWrite` to `EpollConn` with a `reactorSendFn` fast path (`writev` zero-allocation on immediate send, `EPOLLOUT` buffering on `EAGAIN`/`EWOULDBLOCK`), eliminating 4-second `poll()` reactor stalls on slow clients.
6. **Fair Benchmark Session Reuse** (`benchmarks/web-compare/run_bench.py`):
   - Updated `wr_bench` to reuse per-worker session cookies across write iterations instead of creating a new session on every write.

## 2. Verification
- `cmake --build build --target noqeri noqeri-web -j$(nproc)`: **PASSED**
- `tests/native_web_actions.py`, `native_web_fullstack.py`, `native_web_single_file.py`, `native_web_auth.py`, `native_web_session_expiry.py`, `native_web_reactive_security.py`, `native_web_http_deadline.py`, `native_web_route_authz.py`, `native_web_rate_limit.py`, `native_web_proxy_origin.py`, `native_web_shared_sessions.py`: **ALL PASSED**
