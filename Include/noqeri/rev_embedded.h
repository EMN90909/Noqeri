#ifndef NOQERI_REV_EMBEDDED_H
#define NOQERI_REV_EMBEDDED_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef NQ_REV_EMB_CAPACITY
#define NQ_REV_EMB_CAPACITY 32u
#endif

#define NQ_REV_EMB_MAGIC 0x4E515245u /* "NQRE" */
#define NQ_REV_EMB_SCHEMA_VERSION 1u

#define NQ_REV_EMB_FLAG_IN_ISR 0x01u
#define NQ_REV_EMB_FLAG_SUPPRESSED 0x02u
#define NQ_REV_EMB_FLAG_COMMITTED 0x04u

typedef enum NqRevEmbMode {
    NQ_REV_EMB_NORMAL = 0,
    NQ_REV_EMB_RECORD = 1,
    NQ_REV_EMB_REPLAY = 2
} NqRevEmbMode;

typedef enum NqRevEmbPolicy {
    NQ_REV_EMB_STOP_ON_FULL = 0,
    NQ_REV_EMB_RING_OVERWRITE = 1
} NqRevEmbPolicy;

typedef enum NqRevEmbEffectKind {
    NQ_REV_EFF_NONE = 0,
    NQ_REV_EFF_GPIO_READ = 1,
    NQ_REV_EFF_GPIO_WRITE = 2,
    NQ_REV_EFF_I2C_READ = 3,
    NQ_REV_EFF_I2C_WRITE = 4,
    NQ_REV_EFF_SPI_TRANSFER = 5,
    NQ_REV_EFF_UART_RX = 6,
    NQ_REV_EFF_UART_TX = 7,
    NQ_REV_EFF_TIMER_MICROS = 8,
    NQ_REV_EFF_TIMER_DELAY = 9,
    NQ_REV_EFF_ADC_SAMPLE = 10,
    NQ_REV_EFF_MMIO_READ32 = 11,
    NQ_REV_EFF_MMIO_WRITE32 = 12,
    NQ_REV_EFF_ISR_EVENT = 13
} NqRevEmbEffectKind;

typedef enum NqRevEmbMismatchReason {
    NQ_REV_MATCH_OK = 0,
    NQ_REV_MISMATCH_CORRUPT_TRACE = 1,
    NQ_REV_MISMATCH_TRACE_EOF = 2,
    NQ_REV_MISMATCH_EFFECT_KIND = 3,
    NQ_REV_MISMATCH_CHANNEL_OR_PIN = 4,
    NQ_REV_MISMATCH_ARG0 = 5,
    NQ_REV_MISMATCH_UNCOMMITTED = 6
} NqRevEmbMismatchReason;

typedef struct NqRevEmbEvent {
    uint32_t seq;
    uint16_t effect_kind;
    uint16_t channel_or_pin;
    uint32_t arg0;
    int32_t result_i32;
    uint32_t timestamp_us;
    uint32_t flags;
} NqRevEmbEvent;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(NqRevEmbEvent) == 24u, "NqRevEmbEvent must stay compact (24 bytes)");
#endif

/*
 * Immutable recorded trace header sits in the first 24 bytes (covered by crc32).
 * Runtime replay/recording cursors sit after crc32 so host replay inspection
 * advances replay_cursor and suppressed_outputs without invalidating the recorded CRC.
 */
typedef struct NqRevEmbTrace {
    uint32_t magic;
    uint16_t schema_version;
    uint16_t capacity;
    uint32_t count;
    uint32_t write_cursor;
    uint32_t total_seq;
    uint8_t policy;
    uint8_t overflowed;
    uint16_t reserved;
    uint32_t crc32;
    uint32_t replay_cursor;
    uint32_t suppressed_outputs;
    uint8_t mode;
    uint8_t isr_depth;
    uint16_t runtime_pad;
    NqRevEmbEvent events[NQ_REV_EMB_CAPACITY];
} NqRevEmbTrace;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(offsetof(NqRevEmbTrace, crc32) == 24u, "crc32 offset must match 24-byte recorded header");
_Static_assert(offsetof(NqRevEmbTrace, events) == 40u, "events offset must stay aligned at 40 bytes");
#endif

typedef struct NqRevEmbDivergence {
    uint32_t seq;
    uint16_t expected_kind;
    uint16_t actual_kind;
    uint16_t expected_pin;
    uint16_t actual_pin;
    uint32_t expected_arg0;
    uint32_t actual_arg0;
    uint8_t ok;
    uint8_t reason;
} NqRevEmbDivergence;

static inline uint32_t nq_rev_emb_crc32_update(uint32_t crc, const uint8_t* data, size_t len) {
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static inline uint32_t nq_rev_emb_compute_crc32(const NqRevEmbTrace* trace) {
    if (!trace) return 0u;
    uint32_t crc = nq_rev_emb_crc32_update(0u, (const uint8_t*)&trace->magic, 24u);
    uint32_t n = trace->count;
    if (n > trace->capacity) n = trace->capacity;
    if (n > NQ_REV_EMB_CAPACITY) n = NQ_REV_EMB_CAPACITY;
    if (trace->overflowed && trace->policy == (uint8_t)NQ_REV_EMB_RING_OVERWRITE) {
        n = trace->capacity;
    }
    crc = nq_rev_emb_crc32_update(crc, (const uint8_t*)trace->events, (size_t)n * sizeof(NqRevEmbEvent));
    return crc;
}

static inline void nq_rev_emb_init(NqRevEmbTrace* trace, NqRevEmbMode mode, NqRevEmbPolicy policy) {
    if (!trace) return;
    trace->magic = NQ_REV_EMB_MAGIC;
    trace->schema_version = (uint16_t)NQ_REV_EMB_SCHEMA_VERSION;
    trace->capacity = (uint16_t)NQ_REV_EMB_CAPACITY;
    trace->count = 0u;
    trace->write_cursor = 0u;
    trace->total_seq = 0u;
    trace->policy = (uint8_t)policy;
    trace->overflowed = 0u;
    trace->reserved = 0u;
    trace->replay_cursor = 0u;
    trace->suppressed_outputs = 0u;
    trace->mode = (uint8_t)mode;
    trace->isr_depth = 0u;
    trace->runtime_pad = 0u;
    for (size_t i = 0; i < NQ_REV_EMB_CAPACITY; ++i) {
        trace->events[i].seq = 0u;
        trace->events[i].effect_kind = 0u;
        trace->events[i].channel_or_pin = 0u;
        trace->events[i].arg0 = 0u;
        trace->events[i].result_i32 = 0;
        trace->events[i].timestamp_us = 0u;
        trace->events[i].flags = 0u;
    }
    trace->crc32 = nq_rev_emb_compute_crc32(trace);
}

static inline void nq_rev_emb_finalize(NqRevEmbTrace* trace) {
    if (!trace) return;
    trace->crc32 = nq_rev_emb_compute_crc32(trace);
}

static inline int nq_rev_emb_verify(const NqRevEmbTrace* trace) {
    if (!trace) return 0;
    if (trace->magic != NQ_REV_EMB_MAGIC) return 0;
    if (trace->schema_version != (uint16_t)NQ_REV_EMB_SCHEMA_VERSION) return 0;
    if (trace->capacity == 0u || trace->capacity > NQ_REV_EMB_CAPACITY) return 0;
    if (trace->count > trace->capacity) return 0;
    if (trace->write_cursor >= trace->capacity) return 0;
    if (trace->crc32 != nq_rev_emb_compute_crc32(trace)) return 0;
    for (uint32_t i = 0; i < trace->count; ++i) {
        if ((trace->events[i].flags & NQ_REV_EMB_FLAG_COMMITTED) == 0u) return 0;
    }
    return 1;
}

static inline int nq_rev_emb_allow_output(NqRevEmbTrace* trace) {
    if (!trace) return 1;
    if (trace->mode == (uint8_t)NQ_REV_EMB_REPLAY) {
        trace->suppressed_outputs += 1u;
        return 0;
    }
    return 1;
}

static inline void nq_rev_emb_isr_enter(NqRevEmbTrace* trace) {
    if (trace && trace->isr_depth < 255u) {
        trace->isr_depth += 1u;
    }
}

static inline void nq_rev_emb_isr_exit(NqRevEmbTrace* trace) {
    if (trace && trace->isr_depth > 0u) {
        trace->isr_depth -= 1u;
    }
}

static inline int nq_rev_emb_record(
    NqRevEmbTrace* trace,
    uint16_t effect_kind,
    uint16_t channel_or_pin,
    uint32_t arg0,
    int32_t result_i32,
    uint32_t timestamp_us,
    uint8_t extra_flags
) {
    if (!trace || trace->mode != (uint8_t)NQ_REV_EMB_RECORD) return 0;
    if (trace->capacity == 0u || trace->capacity > NQ_REV_EMB_CAPACITY) return 0;

    if (trace->count >= trace->capacity) {
        trace->overflowed = 1u;
        if (trace->policy == (uint8_t)NQ_REV_EMB_STOP_ON_FULL) {
            return 0;
        }
    }

    uint32_t slot = trace->write_cursor % trace->capacity;
    NqRevEmbEvent* ev = &trace->events[slot];
    /* Write uncommitted marker first so torn power-loss writes are rejected by verify(). */
    ev->flags = 0u;
    ev->seq = trace->total_seq++;
    ev->effect_kind = effect_kind;
    ev->channel_or_pin = channel_or_pin;
    ev->arg0 = arg0;
    ev->result_i32 = result_i32;
    ev->timestamp_us = timestamp_us;
    uint32_t flags = (uint32_t)extra_flags | NQ_REV_EMB_FLAG_COMMITTED;
    if (trace->isr_depth > 0u) flags |= NQ_REV_EMB_FLAG_IN_ISR;
    ev->flags = flags;

    trace->write_cursor = (slot + 1u) % trace->capacity;
    if (trace->count < trace->capacity) {
        trace->count += 1u;
    }
    return 1;
}

static inline void nq_rev_emb_begin_replay(NqRevEmbTrace* trace) {
    if (!trace) return;
    trace->mode = (uint8_t)NQ_REV_EMB_REPLAY;
    trace->replay_cursor = 0u;
    trace->suppressed_outputs = 0u;
}

static inline int nq_rev_emb_replay(
    NqRevEmbTrace* trace,
    uint16_t effect_kind,
    uint16_t channel_or_pin,
    uint32_t arg0,
    int32_t* out_result,
    NqRevEmbDivergence* out_div
) {
    NqRevEmbDivergence local_div;
    local_div.seq = 0u;
    local_div.expected_kind = 0u;
    local_div.actual_kind = effect_kind;
    local_div.expected_pin = 0u;
    local_div.actual_pin = channel_or_pin;
    local_div.expected_arg0 = 0u;
    local_div.actual_arg0 = arg0;
    local_div.ok = 0u;
    local_div.reason = (uint8_t)NQ_REV_MISMATCH_CORRUPT_TRACE;

    if (!nq_rev_emb_verify(trace) || trace->mode != (uint8_t)NQ_REV_EMB_REPLAY) {
        if (out_div) *out_div = local_div;
        return 0;
    }
    if (trace->replay_cursor >= trace->count) {
        local_div.reason = (uint8_t)NQ_REV_MISMATCH_TRACE_EOF;
        if (out_div) *out_div = local_div;
        return 0;
    }

    uint32_t idx = trace->replay_cursor;
    if (trace->overflowed && trace->policy == (uint8_t)NQ_REV_EMB_RING_OVERWRITE && trace->count == trace->capacity) {
        idx = (trace->write_cursor + trace->replay_cursor) % trace->capacity;
    }
    const NqRevEmbEvent* ev = &trace->events[idx];
    local_div.seq = ev->seq;
    local_div.expected_kind = ev->effect_kind;
    local_div.expected_pin = ev->channel_or_pin;
    local_div.expected_arg0 = ev->arg0;

    if ((ev->flags & NQ_REV_EMB_FLAG_COMMITTED) == 0u) {
        local_div.reason = (uint8_t)NQ_REV_MISMATCH_UNCOMMITTED;
        if (out_div) *out_div = local_div;
        return 0;
    }
    if (ev->effect_kind != effect_kind) {
        local_div.reason = (uint8_t)NQ_REV_MISMATCH_EFFECT_KIND;
        if (out_div) *out_div = local_div;
        return 0;
    }
    if (ev->channel_or_pin != channel_or_pin) {
        local_div.reason = (uint8_t)NQ_REV_MISMATCH_CHANNEL_OR_PIN;
        if (out_div) *out_div = local_div;
        return 0;
    }
    if (ev->arg0 != arg0) {
        local_div.reason = (uint8_t)NQ_REV_MISMATCH_ARG0;
        if (out_div) *out_div = local_div;
        return 0;
    }

    /* Advance cursor ONLY after all checks succeed. */
    trace->replay_cursor += 1u;
    if (out_result) *out_result = ev->result_i32;
    local_div.ok = 1u;
    local_div.reason = (uint8_t)NQ_REV_MATCH_OK;
    if (out_div) *out_div = local_div;
    return 1;
}

static inline size_t nq_rev_emb_serialized_size(const NqRevEmbTrace* trace) {
    if (!trace) return 0u;
    uint32_t n = trace->count <= NQ_REV_EMB_CAPACITY ? trace->count : NQ_REV_EMB_CAPACITY;
    return 40u + (size_t)n * sizeof(NqRevEmbEvent);
}

static inline size_t nq_rev_emb_serialize(const NqRevEmbTrace* trace, uint8_t* out_buf, size_t out_cap) {
    if (!trace || !out_buf) return 0u;
    size_t needed = nq_rev_emb_serialized_size(trace);
    if (out_cap < needed || needed < 40u) return 0u;
    const uint8_t* hdr = (const uint8_t*)trace;
    for (size_t i = 0; i < 40u; ++i) out_buf[i] = hdr[i];
    size_t body = needed - 40u;
    const uint8_t* evs = (const uint8_t*)trace->events;
    for (size_t i = 0; i < body; ++i) out_buf[40u + i] = evs[i];
    return needed;
}

static inline int nq_rev_emb_deserialize(const uint8_t* buf, size_t len, NqRevEmbTrace* out_trace) {
    if (!buf || !out_trace || len < 40u) return 0;
    uint8_t* hdr = (uint8_t*)out_trace;
    for (size_t i = 0; i < 40u; ++i) hdr[i] = buf[i];
    if (out_trace->magic != NQ_REV_EMB_MAGIC ||
        out_trace->schema_version != (uint16_t)NQ_REV_EMB_SCHEMA_VERSION ||
        out_trace->capacity == 0u ||
        out_trace->capacity > NQ_REV_EMB_CAPACITY ||
        out_trace->count > out_trace->capacity) {
        return 0;
    }
    size_t expected = 40u + (size_t)out_trace->count * sizeof(NqRevEmbEvent);
    if (len != expected) return 0; /* Reject truncated frames AND trailing bytes */
    uint8_t* evs = (uint8_t*)out_trace->events;
    for (size_t i = 0; i < expected - 40u; ++i) evs[i] = buf[40u + i];
    return nq_rev_emb_verify(out_trace);
}

#ifdef __cplusplus
}
#endif

#endif /* NOQERI_REV_EMBEDDED_H */
