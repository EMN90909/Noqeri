#include "noqeri/rev_embedded.h"
#include <cstring>
#include <iostream>
#include <vector>

#define REV_EMB_CHECK(cond)                                                              \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::cerr << "REV_EMB_CHECK failed at line " << __LINE__ << ": " #cond "\n"; \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

namespace {

struct FakeHardware {
    int physicalValveWrites = 0;
    int lastValveValue = 0;
    std::vector<int32_t> adcSamples;
    std::size_t adcIdx = 0;
};

bool tracedAdcSample(NqRevEmbTrace* trace, FakeHardware& hw, uint16_t channel, uint32_t ts, int32_t& out) {
    if (trace->mode == NQ_REV_EMB_REPLAY) {
        NqRevEmbDivergence div{};
        if (nq_rev_emb_replay(trace, NQ_REV_EFF_ADC_SAMPLE, channel, 0u, &out, &div) != 1 || div.ok != 1u) {
            return false;
        }
        return true;
    }
    int32_t raw = hw.adcIdx < hw.adcSamples.size() ? hw.adcSamples[hw.adcIdx++] : 50;
    if (trace->mode == NQ_REV_EMB_RECORD) {
        if (nq_rev_emb_record(trace, NQ_REV_EFF_ADC_SAMPLE, channel, 0u, raw, ts, 0u) != 1) {
            return false;
        }
    }
    out = raw;
    return true;
}

bool tracedValveWrite(NqRevEmbTrace* trace, FakeHardware& hw, uint16_t pin, int32_t value, uint32_t ts) {
    if (trace->mode == NQ_REV_EMB_REPLAY) {
        int32_t replayed = 0;
        NqRevEmbDivergence div{};
        if (nq_rev_emb_replay(trace, NQ_REV_EFF_GPIO_WRITE, pin, (uint32_t)value, &replayed, &div) != 1 || div.ok != 1u) {
            return false;
        }
    } else if (trace->mode == NQ_REV_EMB_RECORD) {
        if (nq_rev_emb_record(trace, NQ_REV_EFF_GPIO_WRITE, pin, (uint32_t)value, value, ts, 0u) != 1) {
            return false;
        }
    }
    /* Physical actuator suppression check: MUST NOT drive physical relay during replay */
    if (nq_rev_emb_allow_output(trace)) {
        hw.physicalValveWrites += 1;
        hw.lastValveValue = value;
    }
    return true;
}

int32_t medianOfThree(int32_t a, int32_t b, int32_t c) {
    if (a <= b) {
        if (b <= c) return b;
        if (a <= c) return c;
        return a;
    }
    if (a <= c) return a;
    if (b <= c) return c;
    return b;
}

int runIrrigationCycle(NqRevEmbTrace* trace, FakeHardware& hw, bool filterSpike, int32_t& outValve) {
    int32_t s0 = 0, s1 = 0, s2 = 0;
    if (!tracedAdcSample(trace, hw, 0u, 1000u, s0)) return -1;
    if (!tracedAdcSample(trace, hw, 0u, 1010u, s1)) return -1;
    if (!tracedAdcSample(trace, hw, 0u, 1020u, s2)) return -1;
    int32_t moisture = filterSpike ? medianOfThree(s0, s1, s2) : s0;
    int32_t valve = moisture < 35 ? 1 : 0;
    if (!tracedValveWrite(trace, hw, 14u, valve, 1030u)) return -1;
    outValve = valve;
    return 0;
}

} // namespace

int main() {
    /* 1. Verify ultra-low MCU memory footprint (< 1 KiB static RAM for 32-event buffer). */
    static_assert(sizeof(NqRevEmbEvent) == 24u, "event must remain 24 bytes");
    static_assert(sizeof(NqRevEmbTrace) <= 1024u, "32-event trace buffer must fit under 1 KiB SRAM");

    /* 2. Record on simulated embedded device: first ADC sample drops to corrupt spike (4%), others normal (62%, 63%). */
    NqRevEmbTrace deviceTrace{};
    nq_rev_emb_init(&deviceTrace, NQ_REV_EMB_RECORD, NQ_REV_EMB_STOP_ON_FULL);
    FakeHardware deviceHw;
    deviceHw.adcSamples = {4, 62, 63};

    nq_rev_emb_isr_enter(&deviceTrace);
    int32_t buggyValve = -1;
    REV_EMB_CHECK(runIrrigationCycle(&deviceTrace, deviceHw, false, buggyValve) == 0);
    nq_rev_emb_isr_exit(&deviceTrace);
    REV_EMB_CHECK(buggyValve == 1);
    REV_EMB_CHECK(deviceHw.physicalValveWrites == 1);
    REV_EMB_CHECK(deviceTrace.count == 4u);
    REV_EMB_CHECK((deviceTrace.events[0].flags & NQ_REV_EMB_FLAG_IN_ISR) != 0u);
    nq_rev_emb_finalize(&deviceTrace);
    REV_EMB_CHECK(nq_rev_emb_verify(&deviceTrace) == 1);

    /* 3. Serialize to fixed byte buffer (UART/SWD export) without heap allocation. */
    uint8_t wire[sizeof(NqRevEmbTrace)]{};
    size_t wireLen = nq_rev_emb_serialize(&deviceTrace, wire, sizeof(wire));
    REV_EMB_CHECK(wireLen == 40u + 4u * sizeof(NqRevEmbEvent));

    /* 4. Host replay reproduces exact bug cleanly while physically suppressing GPIO relay writes. */
    NqRevEmbTrace hostTrace{};
    REV_EMB_CHECK(nq_rev_emb_deserialize(wire, wireLen, &hostTrace) == 1);
    FakeHardware hostHw;
    hostHw.adcSamples = {99, 99, 99}; /* ignored during replay */
    nq_rev_emb_begin_replay(&hostTrace);
    int32_t replayedValve = -1;
    REV_EMB_CHECK(runIrrigationCycle(&hostTrace, hostHw, false, replayedValve) == 0);
    REV_EMB_CHECK(replayedValve == 1);
    REV_EMB_CHECK(hostHw.physicalValveWrites == 0); /* Critical: physical output suppressed */
    REV_EMB_CHECK(hostTrace.suppressed_outputs == 1u);

    /* 5. Divergence detection: patched firmware filters the corrupt spike (valve arg becomes 0 instead of 1). */
    nq_rev_emb_begin_replay(&hostTrace);
    int32_t rs0 = 0, rs1 = 0, rs2 = 0;
    REV_EMB_CHECK(tracedAdcSample(&hostTrace, hostHw, 0u, 1000u, rs0) && rs0 == 4);
    REV_EMB_CHECK(tracedAdcSample(&hostTrace, hostHw, 0u, 1010u, rs1) && rs1 == 62);
    REV_EMB_CHECK(tracedAdcSample(&hostTrace, hostHw, 0u, 1020u, rs2) && rs2 == 63);
    int32_t filtered = medianOfThree(rs0, rs1, rs2);
    int32_t patchedValve = filtered < 35 ? 1 : 0;
    REV_EMB_CHECK(patchedValve == 0);
    int32_t dummyOut = -1;
    NqRevEmbDivergence div{};
    int match = nq_rev_emb_replay(&hostTrace, NQ_REV_EFF_GPIO_WRITE, 14u, (uint32_t)patchedValve, &dummyOut, &div);
    REV_EMB_CHECK(match == 0);
    REV_EMB_CHECK(div.reason == NQ_REV_MISMATCH_ARG0);
    REV_EMB_CHECK(div.expected_arg0 == 1u && div.actual_arg0 == 0u);
    REV_EMB_CHECK(hostTrace.replay_cursor == 3u); /* Cursor did not advance on mismatch */

    /* 6. Security/corruption checks: trailing byte rejection, bit flip CRC failure, torn write rejection. */
    uint8_t badWire[sizeof(NqRevEmbTrace) + 4]{};
    std::memcpy(badWire, wire, wireLen);
    badWire[wireLen] = 0xAA;
    REV_EMB_CHECK(nq_rev_emb_deserialize(badWire, wireLen + 1u, &hostTrace) == 0);

    std::memcpy(badWire, wire, wireLen);
    badWire[wireLen - 5u] ^= 0x01u;
    REV_EMB_CHECK(nq_rev_emb_deserialize(badWire, wireLen, &hostTrace) == 0);

    NqRevEmbTrace tornTrace = deviceTrace;
    tornTrace.events[0].flags &= ~NQ_REV_EMB_FLAG_COMMITTED;
    nq_rev_emb_finalize(&tornTrace);
    REV_EMB_CHECK(nq_rev_emb_verify(&tornTrace) == 0);

    /* 7. Overflow policy checks: STOP_ON_FULL vs RING_OVERWRITE */
    NqRevEmbTrace stopTrace{};
    nq_rev_emb_init(&stopTrace, NQ_REV_EMB_RECORD, NQ_REV_EMB_STOP_ON_FULL);
    for (uint32_t i = 0; i < NQ_REV_EMB_CAPACITY; ++i) {
        REV_EMB_CHECK(nq_rev_emb_record(&stopTrace, NQ_REV_EFF_TIMER_MICROS, 0u, 0u, (int32_t)i, i, 0u) == 1);
    }
    REV_EMB_CHECK(nq_rev_emb_record(&stopTrace, NQ_REV_EFF_TIMER_MICROS, 0u, 0u, 999, 999u, 0u) == 0);
    REV_EMB_CHECK(stopTrace.overflowed == 1u);

    NqRevEmbTrace ringTrace{};
    nq_rev_emb_init(&ringTrace, NQ_REV_EMB_RECORD, NQ_REV_EMB_RING_OVERWRITE);
    for (uint32_t i = 0; i < NQ_REV_EMB_CAPACITY + 5u; ++i) {
        REV_EMB_CHECK(nq_rev_emb_record(&ringTrace, NQ_REV_EFF_TIMER_MICROS, 0u, 0u, (int32_t)i, i, 0u) == 1);
    }
    REV_EMB_CHECK(ringTrace.overflowed == 1u);
    REV_EMB_CHECK(ringTrace.count == NQ_REV_EMB_CAPACITY);
    nq_rev_emb_finalize(&ringTrace);
    nq_rev_emb_begin_replay(&ringTrace);
    int32_t oldest = -1;
    REV_EMB_CHECK(nq_rev_emb_replay(&ringTrace, NQ_REV_EFF_TIMER_MICROS, 0u, 0u, &oldest, &div) == 1);
    REV_EMB_CHECK(oldest == 5);

    std::cout << "REV-Embedded irrigation PASS (trace_bytes=" << sizeof(NqRevEmbTrace)
              << ", wire_bytes=" << wireLen << ")\n";
    return 0;
}
