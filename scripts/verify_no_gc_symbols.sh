#!/usr/bin/env bash
set -euo pipefail

if (($# == 0)); then
  echo "usage: $0 BINARY [BINARY...]" >&2
  exit 2
fi

# Deliberately narrow patterns avoid false positives from legitimate matrix
# trace functions, compiler mark sets, or source comments. The CPU runtime
# must not expose collector entry points or tracing/refcount infrastructure.
for binary in "$@"; do
  [[ -f "$binary" ]] || { echo "missing binary: $binary" >&2; exit 1; }
  symbols="$(nm -a "$binary" 2>/dev/null || true)"
  if grep -Eiq '(^|[^[:alnum:]_])(gc_collect|gc_alloc|garbage_collect|mark_sweep|refcount|reference_count|trace_gc|sweep_gc)([^[:alnum:]_]|$)' <<<"$symbols"; then
    echo "forbidden GC symbol found in $binary" >&2
    grep -Ei 'gc_collect|gc_alloc|garbage_collect|mark_sweep|refcount|reference_count|trace_gc|sweep_gc' <<<"$symbols" >&2
    exit 1
  fi
  echo "no GC symbols: $binary"
done
