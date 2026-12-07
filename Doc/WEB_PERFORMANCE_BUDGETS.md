# Native web performance budgets

Reference workload, Linux x86-64 release executable, warmed loopback HTTP, and clean Chromium Lighthouse:

| Metric | Budget |
|---|---|
| Mobile Lighthouse performance | >=90 |
| Desktop Lighthouse performance | >=95 |
| LCP | <=2500 ms |
| CLS | <=0.1 |
| Lab Event Timing interaction | <=200 ms |
| Warm API p95 (300 sequential requests) | <10 ms |
| Warm browser-cache navigation p95 | <100 ms |
| Idle RSS (reference process) | <20 MiB |

Run the Native web performance budgets workflow. These are pass/fail gates, not reported results. Field INP requires real-user monitoring at the 75th percentile; the lab interaction test is a proxy, not a field INP measurement. Application images, fonts, scripts, hosting latency, databases and traffic can change results.

Set NOQERI_WEB_PUBLIC_CACHE=1 for a wholly stateless unauthenticated SSR app. The server pre-renders at most 128 literal pages and 2 MiB total; authenticated, session, database, action, parameterized and API paths do not enter the cache. GET/HEAD without cookies, credentials or query strings can use the cached HTML; it expires in browsers after 60 seconds. Keep this setting off for private applications. Native HTML supports explicit width, height, loading, decoding and fetchpriority image attributes. Prefetch remains opt-in and bounded. Test tools are not shipped with the executable.
