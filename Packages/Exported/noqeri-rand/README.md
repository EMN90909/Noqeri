# Entropy

Deterministic, portable random generation for tests, simulations, and bounded
runtime fixtures. The API makes seeding explicit; host entropy providers can be
layered above it without changing the core ABI.

```sh
noqeri check src/entropy.noqeri
noqeri test tests
```
