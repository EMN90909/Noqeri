#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
NOQERI_BIN="${ROOT_DIR}/Noqeri/build/noqeri"
# The hosted compiler resolves the native emit-c compiler relative to cwd.
# Other repository fixture paths and temporary artifacts below are absolute.
cd "${ROOT_DIR}/Noqeri"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

echo "=== 1. Noqeri program: record & lock ==="
"$NOQERI_BIN" rev record "${ROOT_DIR}/Noqeri/tests/rev_record_replay.noqeri" \
  --out "${TMP_DIR}/chain.nqrev" \
  --json "${TMP_DIR}/chain.nqrev.json" \
  --lock "${TMP_DIR}/chain.nqrev.lock"

echo "=== 2. Spool workflow: journal, checkpoint, crash recovery, replay ==="
"$NOQERI_BIN" run "${ROOT_DIR}/Spool/tests/spool_rev_test.noqeri" --unsafe

echo "=== 3. NoeQLx journal: trace store, causal query, snapshot, retention, redaction ==="
node "${ROOT_DIR}/Noqeri/scripts/native-build.mjs" "${ROOT_DIR}/NoeQLx/tests/noqlx_rev_test.noqeri" "${TMP_DIR}/noqlx_rev_test" --compiler="$NOQERI_BIN"
"${TMP_DIR}/noqlx_rev_test"

echo "=== 4. Waslor MCP effect: schema hash, quota, redaction, replay ==="
if [ -f "${ROOT_DIR}/Waslor/go.mod" ]; then
  (cd "${ROOT_DIR}/Waslor" && go test ./internal/gantry -run TestRev -v)
else
  echo "SKIP: Waslor is private in public CI (tested in Waslor/.github/workflows/rev.yml)"
fi

echo "=== 5. Stashes artifact: signed .nqrev publish & lock verification ==="
(cd "${ROOT_DIR}/Stashes" && go test ./internal/rev -v)

echo "=== 6. Gantry replay: .nqreplay job verification ==="
cat << EOF > "${TMP_DIR}/chain.nqreplay"
job_name = "cross-repo-rev-chain"
trace = "${TMP_DIR}/chain.nqrev"
program = "${ROOT_DIR}/Noqeri/tests/rev_record_replay.noqeri"
lock = "${TMP_DIR}/chain.nqrev.lock"
proof_out = "${TMP_DIR}/chain.nqproof"
mode = "verify"
strict_lock = true
EOF
"$NOQERI_BIN" rev gantry-run "${TMP_DIR}/chain.nqreplay"

echo "=== 7. Lath inspection: load & diff real .nqrev.json from Noqeri ==="
if [ -f "${ROOT_DIR}/Lath/lib/rev-trace.ts" ]; then
  node --experimental-strip-types -e "
  import fs from 'node:fs';
  import assert from 'node:assert/strict';
  import { diffRevTraces, forkRevTrace } from '${ROOT_DIR}/Lath/lib/rev-trace.ts';
  const doc = JSON.parse(fs.readFileSync('${TMP_DIR}/chain.nqrev.json', 'utf8'));
  assert.ok(doc.event_count >= 3);
  assert.equal(diffRevTraces(doc, doc).diverged, false);
  const forked = forkRevTrace(doc, 2);
  assert.equal(forked.events.length, 2);
  assert.equal(diffRevTraces(doc, forked).diverged, true);
  console.log('PASS: Lath inspected real .nqrev.json trace=' + doc.trace_id + ' events=' + doc.event_count);
  "
else
  echo "SKIP: Lath is private in public CI (tested in Lath/.github/workflows/rev.yml)"
fi

echo "=== PASS: Complete cross-repository REV chain verified ==="
