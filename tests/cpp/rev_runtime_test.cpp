#include "noqeri/noqeri.hpp"
#include <cassert>
#include "rev_test_support.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace noe;

int main() {
    const std::filesystem::path tmpDir = std::filesystem::temp_directory_path() / "noqeri_rev_test";
    std::filesystem::create_directories(tmpDir);

    // 1. Test parsing & type-checking of `effect` declaration and `uses` clause
    const std::string source = R"(
        effect PaymentGateway {
            charge(card: string, amount: i64) -> i64
        }

        function pay(orderId: i64) -> i64 uses PaymentGateway, Clock, Random {
            let t = clockMillis()
            let r = randInt(100, 999)
            let seq = revObserve("PaymentGateway.charge", f"order:{orderId}", "ok")
            return t + r + seq
        }

        let total = pay(42)
        print(total)
    )";

    auto compiled = compileSource(source);
    REV_CHECK(!compiled.diagnostics.hasErrors());

    // 2. Record execution
    RevSession rec(RevMode::Record);
    std::ostringstream recOut;
    {
        RevScopedSession scope(&rec);
        // Run via Interpreter with defaultHostApi
        int rc = Interpreter(defaultHostApi(), false).run(compiled.nir);
        REV_CHECK(rc == 0);
    }
    REV_CHECK(rec.journal().events.size() == 3);
    REV_CHECK(rec.journal().events[0].effectId == "Clock.clockMillis");
    REV_CHECK(rec.journal().events[1].effectId == "Random.randInt");
    REV_CHECK(rec.journal().events[2].effectId == "PaymentGateway.charge");

    // 3. Binary .nqrev write & read + integrity verification
    const auto tracePath = tmpDir / "test.nqrev";
    const auto jsonPath = tmpDir / "test.nqrev.json";
    std::string err;
    REV_CHECK(rec.journal().writeBinary(tracePath, err));
    REV_CHECK(rec.journal().writeJson(jsonPath, err));

    RevJournal loaded;
    REV_CHECK(loaded.readBinary(tracePath, err));
    REV_CHECK(loaded.events.size() == 3);
    REV_CHECK(loaded.rootHash == rec.journal().rootHash);

    // 4. Replay execution must NOT call live functions and must produce identical observations
    RevSession rep(RevMode::Replay);
    rep.journal() = loaded;
    {
        RevScopedSession scope(&rep);
        // Notice: clockMillis and randInt will return the exact recorded values from loaded!
        // Note: revObserve records a custom observation in Record mode; in Replay it returns sequence.
        // Let's test interceptEffect directly for strict replay + divergence too.
        int liveCalls = 0;
        auto v0 = rep.interceptEffect("Clock.clockMillis", "abi:clockMillis", {}, [&](std::string&) -> std::optional<NirValue> {
            ++liveCalls;
            return NirValue(std::int64_t(999999));
        }, err);
        REV_CHECK(v0.has_value() && liveCalls == 0);
        REV_CHECK(std::get<std::int64_t>(*v0) == std::get<std::int64_t>(*revDeserializeNirValue(loaded.events[0].resultPayload)));

        auto v1 = rep.interceptEffect("Random.randInt", "abi:randInt", {NirValue(std::int64_t(100)), NirValue(std::int64_t(999))}, [&](std::string&) -> std::optional<NirValue> {
            ++liveCalls;
            return NirValue(std::int64_t(-1));
        }, err);
        REV_CHECK(v1.has_value() && liveCalls == 0);
        REV_CHECK(std::get<std::int64_t>(*v1) == std::get<std::int64_t>(*revDeserializeNirValue(loaded.events[1].resultPayload)));
    }

    // 5. Divergence detection: mismatched effect or exhausted trace must fail closed (never call live)
    {
        int liveCalls = 0;
        auto div = rep.interceptEffect("Network.httpGet", "call:bad", {NirValue(std::string("https://example.com"))}, [&](std::string&) -> std::optional<NirValue> {
            ++liveCalls;
            return NirValue(std::string("live"));
        }, err);
        REV_CHECK(!div.has_value());
        REV_CHECK(liveCalls == 0);
        REV_CHECK(rep.lastDivergence().diverged);
        REV_CHECK(rep.lastDivergence().sequence == 3);
    }

    // 6. Privacy-aware redaction
    {
        RevSession sec(RevMode::Record);
        sec.recordCustomObservation("Auth.login", "password=super_secret_123", "token=abc_xyz", "redact");
        REV_CHECK(sec.journal().events.size() == 1);
        REV_CHECK(sec.journal().events[0].policyDecision == RevPolicyDecision::Redact);
        REV_CHECK(sec.journal().events[0].inputPayload.find("super_secret_123") == std::string::npos);
        REV_CHECK(sec.journal().events[0].inputPayload.find("[REDACTED:sha256:") != std::string::npos);
    }

    // 7. Fork & Diff
    {
        auto forked = loaded.forkAt(2, "fork-test");
        REV_CHECK(forked.events.size() == 2);
        REV_CHECK(forked.parentTraceId == loaded.traceId);
        auto d = RevJournal::diff(loaded, forked);
        REV_CHECK(d.diverged);
        REV_CHECK(d.sequence == 3);
    }

    // 8. Lock, Effect Schema, Proof, Replay Spec
    {
        RevLock lk;
        lk.compilerHash = loaded.compilerHash;
        lk.runtimeHash = loaded.runtimeHash;
        lk.packageHash = "local";
        lk.effectSchemaHash = revSha256Hex("PaymentGateway");
        lk.rootTraceHash = loaded.rootHash;
        const auto lockPath = tmpDir / "test.nqrev.lock";
        REV_CHECK(writeRevLockFile(lockPath, lk, err));
        RevLock lk2;
        REV_CHECK(readRevLockFile(lockPath, lk2, err));
        REV_CHECK(lk2.rootTraceHash == lk.rootTraceHash);

        const auto proofPath = tmpDir / "test.nqproof";
        REV_CHECK(rep.writeProof(proofPath, true, "verified", err));
        REV_CHECK(std::filesystem::exists(proofPath));
    }

    // 9. Tamper test: flip a single byte in .nqrev and assert integrity check catches it
    {
        const auto tamperedPath = tmpDir / "tampered.nqrev";
        std::filesystem::copy_file(tracePath, tamperedPath, std::filesystem::copy_options::overwrite_existing);
        {
            std::fstream f(tamperedPath, std::ios::in | std::ios::out | std::ios::binary);
            REV_CHECK(f.good());
            f.seekg(0, std::ios::end);
            const auto sz = f.tellg();
            REV_CHECK(sz > 32);
            const auto pos = static_cast<std::streamoff>(sz) - 10;
            f.seekg(pos);
            char b = 0;
            f.read(&b, 1);
            b ^= 0x01;
            f.seekp(pos);
            f.write(&b, 1);
        }
        RevJournal tampered;
        std::string tamperErr;
        REV_CHECK(!tampered.readBinary(tamperedPath, tamperErr));
        REV_CHECK(!tamperErr.empty());
    }

    // 10. Extra / out-of-order effect divergence test
    {
        const std::string mutatedSource = R"(
            effect PaymentGateway {
                charge(card: string, amount: i64) -> i64
            }

            function pay(orderId: i64) -> i64 uses PaymentGateway, Clock, Random {
                let t = clockMillis()
                let r = randInt(100, 999)
                let seq = revObserve("PaymentGateway.charge", f"order:{orderId}", "ok")
                let extra = revObserve("PaymentGateway.audit", f"order:{orderId}", "extra")
                return t + r + seq + extra
            }

            let total = pay(42)
            print(total)
        )";
        auto mutatedCompiled = compileSource(mutatedSource);
        REV_CHECK(!mutatedCompiled.diagnostics.hasErrors());

        RevSession mutRep(RevMode::Replay);
        mutRep.journal() = loaded;
        {
            RevScopedSession scope(&mutRep);
            int rc = Interpreter(defaultHostApi(), false).run(mutatedCompiled.nir);
            REV_CHECK(rc != 0);
        }
        REV_CHECK(mutRep.lastDivergence().diverged);
        REV_CHECK(mutRep.lastDivergence().sequence == 4);
    }

    std::filesystem::remove_all(tmpDir);
    std::cout << "PASS: rev_runtime_test (record, binary .nqrev, replay, no-fallback, redaction, fork, diff, lock/proof, tamper, divergence)\n";
    return 0;
}
