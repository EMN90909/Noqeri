# Env

Portable environment-variable validation and bounded assignment parsing. Host
access remains an explicit runtime adapter; the core package never reads the
process environment implicitly.

```sh
noqeri check src/env.noqeri
noqeri test tests
```
