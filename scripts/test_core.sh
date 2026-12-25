#!/usr/bin/env sh
set -eu

SH=${SH:-./build-selfhost-native/noqeri-stage4-native}
if [ ! -x "$SH" ]; then
  bash ./scripts/bootstrap-native.sh
fi

"$SH" --version
"$SH" targets
"$SH" --selftest
./scripts/verify_no_gc_symbols.sh "$SH"
"$SH" check benchmarks/suite/bench_modulo_heavy.noqeri
"$SH" rev verify benchmarks/suite/bench_modulo_heavy.noqeri
"$SH" swarm benchmarks/suite/bench_bandwidth.noqeri

NQ=${NQ:-./build-werror/noqeri}
if [ ! -x "$NQ" ]; then NQ=./build/noqeri; fi
if [ -x "$NQ" ]; then
  "$NQ" --version
  "$NQ" stage2-status
  "$NQ" selftest
  "$NQ" check examples/hello.noqeri
  "$NQ" check tests/compiler_stage2_core.noqeri
  "$NQ" check tests/generic_records.noqeri
  "$NQ" check tests/generic_collections.noqeri
  "$NQ" check tests/stdlib_deep_foundations.noqeri
  NQ="$NQ" NOQERI_RUNTIME_TESTS=${NOQERI_RUNTIME_TESTS:-0} sh ./scripts/test_maturity.sh
fi

node --test tests/tooling/*.test.mjs
node scripts/stdlib-audit.mjs --json >/dev/null
node scripts/deep-foundations-gate.mjs

echo "Stage-2 / Selfhost NIR core checks passed"
