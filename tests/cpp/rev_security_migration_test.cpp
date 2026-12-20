#include "noqeri/noqeri.hpp"
#include <cassert>
#include <cstring>
#include <filesystem>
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
            assert(rc == 0);
            assert(std::string(buf) == "native_ok:msg1");
            assert(g_cNativeCalls == 1);
        }
        assert(rec.journal().events.size() == 1);
        assert(rec.journal().events[0].effectId == "OpaqueNative.c_crypto_sign");

        RevSession rep(RevMode::Replay);
        rep.journal() = rec.journal();
        char repBuf[128]{};
        {
            RevScopedSession scope(&rep);
            int32_t rc = noqeri_rev_opaque_boundary("c_crypto_sign", "msg1", repBuf, sizeof(repBuf), sampleOpaqueCFunction, nullptr);
            assert(rc == 0);
            assert(std::string(repBuf) == "native_ok:msg1");
            assert(g_cNativeCalls == 1); // MUST NOT invoke live C function during replay!

            // Unrecorded / unexpected opaque native call must fail closed
            int32_t badRc = noqeri_rev_opaque_boundary("c_unbounded_syscall", "x", repBuf, sizeof(repBuf), sampleOpaqueCFunction, nullptr);
            assert(badRc != 0);
            assert(g_cNativeCalls == 1);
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
            assert(v.has_value());
        }
        assert(rec.journal().encrypted);
        assert(rec.journal().events[0].inputPayload.rfind("enc:", 0) == 0);
        assert(rec.journal().events[0].resultPayload.rfind("enc:", 0) == 0);
        assert(rec.journal().events[0].inputPayload.find("4111") == std::string::npos);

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
            assert(!v.has_value());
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
            assert(v.has_value());
            assert(std::get<std::string>(*v) == "token=tok_live_987654");
        }
    }

    // 3. Nested structured redaction & diagnostic secret sanitization
    {
        const std::string nested = R"({"user":{"auth":{"password":"my_secret_pw","api_key":"ak_123"},"card":{"cvv":999}},"public":"safe_val"})";
        const std::string redacted = revRedactStructured(nested);
        assert(redacted.find("my_secret_pw") == std::string::npos);
        assert(redacted.find("ak_123") == std::string::npos);
        assert(redacted.find("999") == std::string::npos);
        assert(redacted.find("safe_val") != std::string::npos);
        assert(redacted.find("[REDACTED:sha256:") != std::string::npos);

        const std::string diag = revSanitizeDiagnostic("auth failed with token=secret_tok_999 and password=abc");
        assert(diag.find("secret_tok_999") == std::string::npos);
        assert(diag.find("abc") == std::string::npos);
    }

    // 4. Keyed privacy hash (prevents rainbow-table secret leakage)
    {
        const std::string h1 = revHmacSha256Hex("tenant-a-salt", "1234");
        const std::string h2 = revHmacSha256Hex("tenant-b-salt", "1234");
        assert(h1 != h2);
        assert(h1 != revSha256Hex("1234"));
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
        assert(!rec.journal().authorizeAccess(wrongTenant, "replay", 1000, err));

        RevAccessContext noReplay;
        noReplay.tenantId = "tenant-alpha";
        noReplay.authorizedForReplay = false;
        assert(!rec.journal().authorizeAccess(noReplay, "replay", 1000, err));

        RevAccessContext validCtx;
        validCtx.tenantId = "tenant-alpha";
        validCtx.authorizedForReplay = true;
        validCtx.authorizedForDelete = true;
        assert(rec.journal().authorizeAccess(validCtx, "replay", 1000, err));
        // Expired retention must block access
        assert(!rec.journal().authorizeAccess(validCtx, "replay", 3000, err));

        // Tombstone delete
        assert(rec.journal().tombstoneDelete(validCtx, err));
        assert(rec.journal().deleted);
        assert(!rec.journal().verifyIntegrity(err));
    }

    // 6. Compiler / runtime version migration (0.1.5 -> 1)
    {
        RevSession legacy(RevMode::Record);
        legacy.journal().formatVersion = "0.1.5";
        legacy.journal().compilerHash = "noqeri-0.1.5";
        legacy.journal().runtimeHash = "rt-0.1.5";
        legacy.recordCustomObservation("Std.Clock.now", "0", "1700000000");
        assert(legacy.journal().migrateFromLegacy("noqeri-0.1.6", "rt-0.1.6", err));
        assert(legacy.journal().formatVersion == "1");
        assert(legacy.journal().events[0].effectId == "Clock.clockMillis");
        assert(legacy.journal().verifyIntegrity(err));
    }

    std::cout << "PASS: rev_security_migration_test (opaque C/C++ boundary, encryption, nested redaction, keyed hash, multi-tenancy, retention/delete, 0.1.5->0.1.6 migration)\n";
    return 0;
}
