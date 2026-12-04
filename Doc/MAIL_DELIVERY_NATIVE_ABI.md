# Experimental native mail delivery ABI

Linux host runtime only; no parser, VM, Noemailer repository, or SMTP/MCP policy changes.
This uses OpenSSL EVP PKCS#1 v1.5 SHA-256 signing and verification of supplied
bytes (RFC 6376 signing algorithm), not RSA-PSS. The caller handles DKIM
canonicalization, key publication and base64. PEM private keys are unencrypted;
use an application-owned secure key store. No external command or Python needed.

The optional SQLite 3.35+ adapter persists per-recipient immutable IDs and
opaque payloads with WAL and FULL synchronous mode. Queue claims are atomic,
including across distinct handles/processes. Each worker must supply a globally
unique token never reused, and may only retry definitive non-delivery. Due times
are absolute Unix milliseconds; retry_delay is a saturating policy primitive,
not a scheduler. Delivered, failed and uncertain IDs remain as tombstones.
Use a private directory and enforce application-level disk limits, retry caps,
retention, worker lifecycle, and operational monitoring. No distributed lease
or automatic recovery while another worker is active.

After all workers have stopped, recover moves interrupted claims to uncertain;
it does not send them again. SMTP cannot guarantee exactly-once delivery after
an ambiguous remote acknowledgement. Reconciliation/explicit resend is an
application concern. No automatic retry of uncertain deliveries.

Build on Linux:
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --target noqeri noqeri-mail-delivery-test
    ctest --test-dir build -R '^noqeri-mail-delivery' --output-on-failure

The host test covers signature generation/verification, saturation, two-handle
claim contention, stale tokens, retry timing, reopen and uncertain recovery.
The separate native compiler link fixture only exercises the scalar retry ABI;
pointer ABI, full SDK distribution, Loom automatic linking, fault-injection,
cross-platform targets and actual SMTP throughput are not qualified.
Existing mailbox workers and TLS are separate primitives. Inbound SMTP state
machine, pool lifecycle, SMTP delivery workers, PostgreSQL/NoeSQL queue adapters,
MCP server and AI tools remain application work. This is not a production-ready
mailer or a complete native compiler integration.
