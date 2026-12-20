#pragma once
#include "nir.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace noe {

enum class RevMode {
    Live,
    Record,
    Replay,
    Simulate,
    Verify
};

enum class RevPolicyDecision {
    Allow,
    Redact,
    Deny,
    IdempotentCommit
};

enum class RevEventStatus {
    Committed,
    Simulated,
    Replayed
};

struct RevAccessContext {
    std::string tenantId = "default";
    std::string principalId = "system";
    bool authorizedForReplay = true;
    bool authorizedForDecrypt = false;
    bool authorizedForDelete = false;
};

struct RevEvent {
    std::string traceId;
    std::string executionId;
    std::uint64_t parentEventId = 0;
    std::uint64_t sequence = 0;

    std::string effectId;
    std::string callSiteId;

    std::string packageHash;
    std::string moduleHash;
    std::string functionName;
    std::string compilerHash;
    std::string runtimeHash;

    std::string inputSchema;
    std::string inputHash;
    std::string inputPayload;

    std::string resultSchema;
    std::string resultPayload;
    std::string resultHash;

    std::int64_t clockMs = 0;
    std::string schedulerDecision;
    std::uint32_t retryAttempt = 0;
    std::string failureState;

    RevPolicyDecision policyDecision = RevPolicyDecision::Allow;
    RevEventStatus status = RevEventStatus::Committed;
    std::string eventHash;
};

struct RevEffectOperation {
    std::string name;
    std::vector<std::string> paramTypes;
    std::string returnType;
};

struct RevEffectSchema {
    std::string name;
    std::string version = "1.0.0";
    std::vector<RevEffectOperation> operations;
    std::string schemaHash;
};

struct RevLock {
    std::string schemaVersion = "1";
    std::string compilerHash;
    std::string runtimeHash;
    std::string packageHash;
    std::string effectSchemaHash;
    std::string rootTraceHash;
};

struct RevReplaySpec {
    std::string jobName;
    std::string tracePath;
    std::string programPath;
    std::string lockPath;
    std::string proofOutPath;
    std::string mode = "verify";
    bool strictLock = true;
};

struct RevDivergence {
    bool diverged = false;
    std::uint64_t sequence = 0;
    std::uint64_t parentEventId = 0;
    std::string expectedEffectId;
    std::string actualEffectId;
    std::string expectedInputHash;
    std::string actualInputHash;
    std::string reason;
};

struct RevJournal {
    std::string formatVersion = "1";
    std::string traceId;
    std::string executionId;
    std::string parentTraceId;
    std::uint64_t forkedAtSequence = 0;
    std::string tenantId = "default";
    std::int64_t createdAtMs = 0;
    std::int64_t retentionUntilMs = 0;
    bool deleted = false;
    bool encrypted = false;
    std::string compilerHash;
    std::string runtimeHash;
    std::string packageHash;
    std::string rootHash;
    std::vector<RevEvent> events;

    std::string computeRootHash() const;
    bool verifyIntegrity(std::string& error) const;

    bool authorizeAccess(const RevAccessContext& ctx, const std::string& action, std::int64_t nowMs, std::string& error) const;
    bool applyRetention(std::int64_t nowMs);
    bool tombstoneDelete(const RevAccessContext& ctx, std::string& error);
    bool migrateFromLegacy(const std::string& targetCompilerHash, const std::string& targetRuntimeHash, std::string& error);

    bool writeBinary(const std::filesystem::path& path, std::string& error) const;
    bool readBinary(const std::filesystem::path& path, std::string& error);

    std::string toJson() const;
    bool writeJson(const std::filesystem::path& path, std::string& error) const;

    RevJournal forkAt(std::uint64_t sequence, const std::string& newTraceId = "") const;
    static RevDivergence diff(const RevJournal& expected, const RevJournal& actual);
};

class RevSession {
public:
    explicit RevSession(RevMode mode = RevMode::Live);

    RevMode mode() const { return mode_; }
    void setMode(RevMode mode) { mode_ = mode; }

    RevJournal& journal() { return journal_; }
    const RevJournal& journal() const { return journal_; }

    void setAccessContext(const RevAccessContext& ctx) { accessCtx_ = ctx; }
    const RevAccessContext& accessContext() const { return accessCtx_; }

    void setTenantId(const std::string& tenantId) {
        journal_.tenantId = tenantId;
        accessCtx_.tenantId = tenantId;
    }
    void setEncryptionKey(const std::string& key) { encryptionKey_ = key; journal_.encrypted = !key.empty(); }
    void setPrivacySalt(const std::string& salt) { privacySalt_ = salt; }
    void setAllowIdempotentCommitReplay(bool allow) { allowIdempotentCommitReplay_ = allow; }

    void setContext(const std::string& functionName, const std::string& callSiteId);
    void pushCausalParent(std::uint64_t eventId);
    void popCausalParent();
    std::uint64_t currentParentEventId() const;

    void registerSimulationHandler(
        const std::string& effectId,
        std::function<std::optional<NirValue>(const std::vector<NirValue>&, std::string&)> handler);

    std::optional<NirValue> interceptEffect(
        const std::string& effectId,
        const std::string& callSiteId,
        const std::vector<NirValue>& args,
        const std::function<std::optional<NirValue>(std::string&)>& liveFn,
        std::string& error);

    // Mandatory boundary for opaque/native C and C++ effects.
    std::optional<NirValue> interceptOpaqueNative(
        const std::string& symbolName,
        const std::vector<NirValue>& args,
        const std::function<std::optional<NirValue>(std::string&)>& nativeFn,
        std::string& error);

    std::uint64_t recordCustomObservation(
        const std::string& effectId,
        const std::string& inputPayload,
        const std::string& resultPayload,
        const std::string& policy = "allow");

    const RevDivergence& lastDivergence() const { return lastDivergence_; }
    std::size_t replayCursor() const { return replayCursor_; }
    bool replayExhausted() const { return replayCursor_ >= journal_.events.size(); }

    bool writeProof(const std::filesystem::path& path, bool matched, const std::string& details, std::string& error) const;

private:
    RevMode mode_ = RevMode::Live;
    RevJournal journal_;
    RevAccessContext accessCtx_;
    std::string encryptionKey_;
    std::string privacySalt_;
    bool allowIdempotentCommitReplay_ = false;
    std::size_t replayCursor_ = 0;
    std::uint64_t nextSequence_ = 1;
    std::vector<std::uint64_t> causalStack_;
    std::string currentFunction_ = "main";
    std::string currentCallSite_ = "top-level";
    RevDivergence lastDivergence_;
    std::unordered_map<std::string, std::function<std::optional<NirValue>(const std::vector<NirValue>&, std::string&)>> simHandlers_;
};

RevSession* activeRevSession();
void setActiveRevSession(RevSession* session);

struct RevScopedSession {
    RevSession* prev = nullptr;
    explicit RevScopedSession(RevSession* next) : prev(activeRevSession()) { setActiveRevSession(next); }
    ~RevScopedSession() { setActiveRevSession(prev); }
};

// Helper utilities
const char* revModeName(RevMode mode);
std::optional<RevMode> parseRevMode(const std::string& text);
std::string revSha256Hex(const std::string& data);
std::string revHmacSha256Hex(const std::string& key, const std::string& data);
std::string revEncryptPayload(const std::string& plaintext, const std::string& key);
bool revDecryptPayload(const std::string& encoded, const std::string& key, std::string& outPlaintext);
std::string revSerializeNirValue(const NirValue& value);
std::optional<NirValue> revDeserializeNirValue(const std::string& payload);
std::string revInferSchema(const std::vector<NirValue>& values);
std::string revRedactText(const std::string& input);
std::string revRedactStructured(const std::string& input);
std::string revSanitizeDiagnostic(const std::string& msg);
bool revIsSensitiveKey(const std::string& key);
std::string revMapAbiEffectId(const std::string& abiName);

bool writeRevLockFile(const std::filesystem::path& path, const RevLock& lock, std::string& error);
bool readRevLockFile(const std::filesystem::path& path, RevLock& lock, std::string& error);
bool writeRevEffectFile(const std::filesystem::path& path, const std::vector<RevEffectSchema>& schemas, std::string& error);
bool readRevReplayFile(const std::filesystem::path& path, RevReplaySpec& spec, std::string& error);

} // namespace noe

extern "C" {
// Mandatory C ABI boundary for opaque native C/C++ effects.
// Returns 0 on success, non-zero on failure or replay divergence.
int32_t noqeri_rev_opaque_boundary(
    const char* symbol_name,
    const char* input_payload,
    char* out_buf,
    size_t out_cap,
    int32_t (*native_fn)(const char* input, char* out_buf, size_t out_cap, void* ctx),
    void* ctx);
}
