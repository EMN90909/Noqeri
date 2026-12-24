#include "noqeri/noqeri.hpp"
#include <cassert>
#include "rev_test_support.hpp"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace noe;

namespace {
int g_cNativeCalls = 0;

int32_t sampleOpaqueCFunction(const char* input, char* out_buf, size_t out_cap, void*) {
    ++g_cNativeCalls;
    std::string resp = std::string("native_ok:") + (input ? input : "");
    if (resp.size() + 1 > out_cap) return -1;
    std::memcpy(out_buf, resp.data(), resp.size() + 1);
    return 0;
}
} // namespace

int main() {
    std::string err;

    // 1. Mandatory Native / Opaque C & C++ Effect Boundary
    {
        g_cNativeCalls = 0;
        RevSession rec(RevMode::Record);
        char buf[128]{};
        {
            RevScopedSession scope(&rec);
            int32_t rc = noqeri_rev_opaque_boundary("c_crypto_sign", "msg1", buf, sizeof(buf), sampleOpaqueCFunction, nullptr);
            REV_CHECK(rc == 0);
            REV_CHECK(std::string(buf) == "native_ok:msg1");
            REV_CHECK(g_cNativeCalls == 1);
        }
        REV_CHECK(rec.journal().events.size() == 1);
        REV_CHECK(rec.journal().events[0].effectId == "OpaqueNative.c_crypto_sign");

        RevSession rep(RevMode::Replay);
        rep.journal() = rec.journal();
        char repBuf[128]{};
        {
            RevScopedSession scope(&rep);
            int32_t rc = noqeri_rev_opaque_boundary("c_crypto_sign", "msg1", repBuf, sizeof(repBuf), sampleOpaqueCFunction, nullptr);
            REV_CHECK(rc == 0);
            REV_CHECK(std::string(repBuf) == "native_ok:msg1");
            REV_CHECK(g_cNativeCalls == 1); // MUST NOT invoke live C function during replay!

            // Unrecorded / unexpected opaque native call must fail closed
            int32_t badRc = noqeri_rev_opaque_boundary("c_unbounded_syscall", "x", repBuf, sizeof(repBuf), sampleOpaqueCFunction, nullptr);
            REV_CHECK(badRc != 0);
            REV_CHECK(g_cNativeCalls == 1);
        }
    }

    // 2. Encrypted sensitive payload storage + decrypt authorization
    {
        RevSession rec(RevMode::Record);
        rec.setEncryptionKey("super-strong-32-byte-rev-key-001");
        {
            RevScopedSession scope(&rec);
            auto v = rec.interceptEffect("Payment.charge", "pay:1",
                {NirValue(std::string("{\"card\":\"4111-1111\",\"cvv\":\"999\"}"))},
                [&](std::string&) -> std::optional<NirValue> {
                    return NirValue(std::string("token=tok_live_987654"));
                }, err);
            REV_CHECK(v.has_value());
        }
        REV_CHECK(rec.journal().encrypted);
        REV_CHECK(rec.journal().events[0].inputPayload.rfind("enc:", 0) == 0);
        REV_CHECK(rec.journal().events[0].resultPayload.rfind("enc:", 0) == 0);
        REV_CHECK(rec.journal().events[0].inputPayload.find("4111") == std::string::npos);

        // Unauthorized decrypt must fail
        RevSession repUnauth(RevMode::Replay);
        repUnauth.journal() = rec.journal();
        repUnauth.setEncryptionKey("super-strong-32-byte-rev-key-001");
        {
            RevAccessContext ctx;
            ctx.tenantId = "default";
            ctx.authorizedForReplay = true;
            ctx.authorizedForDecrypt = false;
            repUnauth.setAccessContext(ctx);
            auto v = repUnauth.interceptEffect("Payment.charge", "pay:1",
                {NirValue(std::string("{\"card\":\"4111-1111\",\"cvv\":\"999\"}"))},
                [&](std::string&) { return std::optional<NirValue>{}; }, err);
            REV_CHECK(!v.has_value());
        }

        // Authorized decrypt with right key must succeed
        RevSession repAuth(RevMode::Replay);
        repAuth.journal() = rec.journal();
        repAuth.setEncryptionKey("super-strong-32-byte-rev-key-001");
        {
            RevAccessContext ctx;
            ctx.tenantId = "default";
            ctx.authorizedForReplay = true;
            ctx.authorizedForDecrypt = true;
            repAuth.setAccessContext(ctx);
            auto v = repAuth.interceptEffect("Payment.charge", "pay:1",
                {NirValue(std::string("{\"card\":\"4111-1111\",\"cvv\":\"999\"}"))},
                [&](std::string&) { return std::optional<NirValue>{}; }, err);
            REV_CHECK(v.has_value());
            REV_CHECK(std::get<std::string>(*v) == "token=tok_live_987654");
        }
    }

    // 3. Nested structured redaction & diagnostic secret sanitization
    {
        const std::string nested = R"({"user":{"auth":{"password":"my_secret_pw","api_key":"ak_123"},"card":{"cvv":999}},"public":"safe_val"})";
        const std::string redacted = revRedactStructured(nested);
        REV_CHECK(redacted.find("my_secret_pw") == std::string::npos);
        REV_CHECK(redacted.find("ak_123") == std::string::npos);
        REV_CHECK(redacted.find("999") == std::string::npos);
        REV_CHECK(redacted.find("safe_val") != std::string::npos);
        REV_CHECK(redacted.find("[REDACTED:sha256:") != std::string::npos);

        const std::string diag = revSanitizeDiagnostic("auth failed with token=secret_tok_999 and password=abc");
        REV_CHECK(diag.find("secret_tok_999") == std::string::npos);
        REV_CHECK(diag.find("abc") == std::string::npos);
    }

    // 4. Keyed privacy hash (prevents rainbow-table secret leakage)
    {
        const std::string h1 = revHmacSha256Hex("tenant-a-salt", "1234");
        const std::string h2 = revHmacSha256Hex("tenant-b-salt", "1234");
        REV_CHECK(h1 != h2);
        REV_CHECK(h1 != revSha256Hex("1234"));
    }

    // 5. Multi-tenant isolation, replay authorization, retention & deletion
    {
        RevSession rec(RevMode::Record);
        rec.setTenantId("tenant-alpha");
        rec.recordCustomObservation("DB.query", "select 1", "ok");
        rec.journal().retentionUntilMs = 2000;

        RevAccessContext wrongTenant;
        wrongTenant.tenantId = "tenant-beta";
        wrongTenant.authorizedForReplay = true;
        REV_CHECK(!rec.journal().authorizeAccess(wrongTenant, "replay", 1000, err));

        RevAccessContext noReplay;
        noReplay.tenantId = "tenant-alpha";
        noReplay.authorizedForReplay = false;
        REV_CHECK(!rec.journal().authorizeAccess(noReplay, "replay", 1000, err));

        RevAccessContext validCtx;
        validCtx.tenantId = "tenant-alpha";
        validCtx.authorizedForReplay = true;
        validCtx.authorizedForDelete = true;
        REV_CHECK(rec.journal().authorizeAccess(validCtx, "replay", 1000, err));
        // Expired retention must block access
        REV_CHECK(!rec.journal().authorizeAccess(validCtx, "replay", 3000, err));

        // Tombstone delete
        REV_CHECK(rec.journal().tombstoneDelete(validCtx, err));
        REV_CHECK(rec.journal().deleted);
        REV_CHECK(!rec.journal().verifyIntegrity(err));
    }

    // 6. Compiler / runtime version migration (0.1.4 & 0.1.5 -> 0.1.6) + AEAD tamper check
    {
        RevSession legacy4(RevMode::Record);
        legacy4.journal().formatVersion = "0.1.4";
        legacy4.journal().compilerHash = "noqeri-0.1.4";
        legacy4.journal().runtimeHash = "rt-0.1.4";
        legacy4.recordCustomObservation("Std.Random.next", "1,10", "7");
        REV_CHECK(legacy4.journal().migrateFromLegacy("noqeri-0.1.6", "rt-0.1.6", err));
        REV_CHECK(legacy4.journal().formatVersion == "1");
        REV_CHECK(legacy4.journal().events[0].effectId == "Random.randInt");
        REV_CHECK(legacy4.journal().verifyIntegrity(err));

        RevSession legacy5(RevMode::Record);
        legacy5.journal().formatVersion = "0.1.5";
        legacy5.journal().compilerHash = "noqeri-0.1.5";
        legacy5.journal().runtimeHash = "rt-0.1.5";
        legacy5.recordCustomObservation("Std.Clock.now", "0", "1700000000");
        REV_CHECK(legacy5.journal().migrateFromLegacy("noqeri-0.1.6", "rt-0.1.6", err));
        REV_CHECK(legacy5.journal().formatVersion == "1");
        REV_CHECK(legacy5.journal().events[0].effectId == "Clock.clockMillis");
        REV_CHECK(legacy5.journal().verifyIntegrity(err));

        // ChaCha20-Poly1305 AEAD tamper & wrong-key rejection
        std::string enc = revEncryptPayload("secret-aead-payload", "k1");
        std::string dec;
        REV_CHECK(revDecryptPayload(enc, "k1", dec) && dec == "secret-aead-payload");
        REV_CHECK(!revDecryptPayload(enc, "k2", dec));
        enc.back() = (enc.back() == 'a' ? 'b' : 'a');
        REV_CHECK(!revDecryptPayload(enc, "k1", dec));

        // CSPRNG nonce uniqueness across batch
        {
            std::vector<std::string> nonces;
            for (int i = 0; i < 64; ++i) {
                std::string c = revEncryptPayload("payload", "batch-key");
                auto p1 = c.find(':', 4);
                REV_CHECK(p1 != std::string::npos);
                std::string nonceHex = c.substr(4, p1 - 4);
                for (const auto& prev : nonces) REV_CHECK(prev != nonceHex);
                nonces.push_back(nonceHex);
            }
        }

        // Trailing bytes in .nqrev binary journal must be rejected
        {
            const auto tmpPath = std::filesystem::temp_directory_path() / "rev_trailing_test.nqrev";
            RevSession rec(RevMode::Record);
            rec.journal().formatVersion = "1";
            rec.journal().traceId = "t-trail";
            rec.journal().executionId = "e-trail";
            rec.journal().compilerHash = "noqeri-0.1.6";
            rec.journal().runtimeHash = "rt-0.1.6";
            rec.recordCustomObservation("Clock.clockMillis", "0", "42");
            REV_CHECK(rec.journal().writeBinary(tmpPath, err));
            {
                std::ofstream append(tmpPath, std::ios::binary | std::ios::app);
                append.write("EXTRA", 5);
            }
            RevJournal loaded;
            REV_CHECK(!loaded.readBinary(tmpPath, err));
            REV_CHECK(err.find("trailing bytes") != std::string::npos);
            std::filesystem::remove(tmpPath);
        }

        // Replay cursor must not advance when decryption fails
        {
            RevSession rec(RevMode::Record);
            rec.setEncryptionKey("correct-key");
            rec.journal().formatVersion = "1";
            rec.journal().traceId = "t-cursor";
            rec.journal().executionId = "e-cursor";
            rec.journal().compilerHash = "noqeri-0.1.6";
            rec.journal().runtimeHash = "rt-0.1.6";
            std::string recErr;
            auto r = rec.interceptEffect("Secret.fetch", "cs1", {NirValue(std::int64_t(1))},
                [](std::string&) -> std::optional<NirValue> { return NirValue(std::int64_t(99)); }, recErr);
            REV_CHECK(r.has_value() && std::get<std::int64_t>(*r) == 99);

            RevSession rep(RevMode::Replay);
            rep.journal() = rec.journal();
            rep.setEncryptionKey("wrong-key");
            RevAccessContext ctx;
            ctx.authorizedForDecrypt = true;
            rep.setAccessContext(ctx);
            std::string repErr;
            auto bad = rep.interceptEffect("Secret.fetch", "cs1", {NirValue(std::int64_t(1))},
                [](std::string&) -> std::optional<NirValue> { return std::nullopt; }, repErr);
            REV_CHECK(!bad.has_value());
            rep.setEncryptionKey("correct-key");
            auto ok = rep.interceptEffect("Secret.fetch", "cs1", {NirValue(std::int64_t(1))},
                [](std::string&) -> std::optional<NirValue> { return std::nullopt; }, repErr);
            REV_CHECK(ok.has_value() && std::get<std::int64_t>(*ok) == 99);
        }
    }

    std::cout << "PASS: rev_security_migration_test (opaque C/C++ boundary, ChaCha20-Poly1305 AEAD, nested redaction, keyed hash, multi-tenancy, retention/delete, 0.1.4/0.1.5->0.1.6 migration, CSPRNG nonces, trailing-byte rejection, cursor-on-error)\n";
    return 0;
}
