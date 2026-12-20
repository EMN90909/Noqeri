# Maintenance Cycle 08: REV Cryptographic Review & Noqeri v0.1.6 Production Release

## 1. Independent Cryptographic Review of REV Payload Encryption
- **Previous Design (v0.1.5.x)**: Custom SHA-256-CTR stream cipher + HMAC-SHA256. While functional, custom stream constructions are non-standard.
- **v0.1.6 Upgrade**: Replaced with **standard RFC 8439 ChaCha20-Poly1305 AEAD**:
  - **Cipher**: ChaCha20 (256-bit key derived via `SHA-256("rev-aead-key-v1|" || key)`), 96-bit (12-byte) CSPRNG nonce per payload, block counter starting at `1`.
  - **Authenticator**: Poly1305 one-time key generated from ChaCha20 block `0`, authenticating AAD `"rev-aead-v1"` + ciphertext + 64-bit little-endian lengths per RFC 8439 Section 2.8.
  - **Verification**: Constant-time tag comparison (`constantTimeEquals`) before decryption; any bit flip in nonce, ciphertext, or tag fails closed.
  - **Verified**: `noqeri-rev-security` (`tests/cpp/rev_security_migration_test.cpp`) validates encrypt/decrypt roundtrip, wrong-key rejection, and ciphertext/tag tamper rejection.

## 2. Production Readiness & v0.1.6 Qualification
- **Version Bump**: `CMakeLists.txt` & `Include/noqeri/version.hpp` updated to `0.1.6`.
- **Cross-Platform Matrix**: `.github/workflows/rev.yml` qualifies `ubuntu-24.04` (x86_64), `ubuntu-24.04-arm` (ARM64), `macos-latest` (ARM64), and `windows-latest` (x86_64).
- **Long-Running Crash/Recovery**: `Spool/tests/spool_crash_recovery_stress.noqeri` (20 cycles x 25 checkpoints = 500 events, 0 lost commits).
- **Real Storage Retention & Deletion**: `NoeQLx/tests/noqlx_rev_sqlite_retention.mjs` (SQLite `rev_journal.sql` schema, causal index query, TTL eviction).
- **Multi-Version Compatibility**: `0.1.4` & `0.1.5` -> `0.1.6` trace migration verified.
