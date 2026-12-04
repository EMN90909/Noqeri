#ifndef NOQERI_MAIL_DELIVERY_H
#define NOQERI_MAIL_DELIVERY_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Native host ABI. Return negative errno-style codes on failure.
 * Keys are unencrypted PEM; signatures are binary PKCS#1 v1.5 SHA-256
 * (not RSA-PSS). A caller must perform DKIM header canonicalization first. */
int64_t nq_mail_rsa_sha256_sign(const uint8_t* key, size_t key_size,
    const uint8_t* data, size_t data_size, uint8_t* signature, size_t capacity);
/* 1 valid, 0 invalid, negative on malformed key or internal error. */
int nq_mail_rsa_sha256_verify(const uint8_t* key, size_t key_size,
    const uint8_t* data, size_t data_size, const uint8_t* signature, size_t size);
/* Saturating base * 2^attempt, capped at maximum; zero for invalid policy. */
uint64_t nq_mail_retry_delay(uint64_t base, uint64_t maximum, uint32_t attempt);

/* SQLite queue adapter. Use an application-owned private directory.
 * Each recipient has an immutable application-generated id and opaque payload.
 * A handle may be used concurrently; close only after all calls have stopped.
 * All time values are nonnegative Unix milliseconds. */
typedef struct nq_mail_queue nq_mail_queue;
nq_mail_queue* nq_mail_queue_open(const char* path);
void nq_mail_queue_close(nq_mail_queue*);
int nq_mail_queue_enqueue(nq_mail_queue*, const char* id,
    const uint8_t* payload, size_t size, int64_t due);
/* Atomically claim the next due record. Unique, never reused caller token.
 * id buffer must hold at least 129 bytes. 1 claimed, 0 empty, negative error. */
int nq_mail_queue_claim(nq_mail_queue*, const char* token, int64_t now,
    char* id, size_t capacity);
/* Read a claimed payload; returns bytes, or negative error. */
int64_t nq_mail_queue_read(nq_mail_queue*, const char* id, const char* token,
    uint8_t* output, size_t capacity);
/* Outcome: 0 delivered, 1 retry (only known non-delivery), 2 permanent failure,
 * 3 uncertain. Returns 0 on committed transition, -ENOENT for stale claim.
 * An uncertain record is NEVER automatically retried. */
int nq_mail_queue_finish(nq_mail_queue*, const char* id, const char* token,
    int outcome, int64_t next_due);
/* Offline recovery only, after all workers in all processes are stopped.
 * Converts every outstanding claim to uncertain, not to ready. */
int nq_mail_queue_recover(nq_mail_queue*);
#ifdef __cplusplus
}
#endif
#endif
