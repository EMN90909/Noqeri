# Maintenance Cycle 10: REV Security Hardening & Replay Integrity

## 1. Audit Verification Summary
Verified the static audit findings against `Runtime/native/rev_runtime.cpp` and `tests/cpp/rev_security_migration_test.cpp` on `main`:
- **Confirmed & Fixed**:
  1. `std::random_device` was used for ChaCha20-Poly1305 12-byte nonces. Replaced with platform CSPRNG (`getrandom()` + `/dev/urandom` fallback on Linux, `BCryptGenRandom` on Windows, `arc4random_buf` on Apple/BSD) with fail-closed behavior.
  2. `RevJournal::readBinary()` silently ignored trailing bytes after the `count` recorded events. Added strict EOF check (`trailing bytes after .nqrev events`).
  3. `RevSession::interceptEffect()` incremented `replayCursor_` before decryption and deserialization succeeded, consuming an event on failed replay. Moved `replayCursor_` increment to after decryption, hash verification, and deserialization succeed.
  4. `RevSession::interceptEffect()` did not independently verify `expected.resultHash` against the decrypted/deserialized `payload`. Added result-hash verification at the replay boundary.

## 2. Remaining Architectural Items (Tracked for Next Cycles)
- **Proof Authenticity**: `writeProof()` writes an unsigned JSON report (tamper-evident via root hash, not cryptographically signed with a verifier identity).
- **KDF**: `deriveAeadKey()` uses `SHA-256("rev-aead-key-v1|" || key)` (suitable for 256-bit machine keys; Argon2id/scrypt needed if human passwords are used).
- **Sensitivity Classification**: Inferred from effect/call-site/input strings; explicit schema-level sensitivity and safe-by-default redaction/encryption for unknown effects recommended.

## 3. Verification
- `cmake --build build --target noqeri-rev-security-test && ./build/noqeri-rev-security-test`: **PASSED** (including new tests for CSPRNG nonce uniqueness, trailing-byte rejection, and replay cursor-on-error).
