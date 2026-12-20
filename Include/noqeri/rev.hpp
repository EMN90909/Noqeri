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
    std::string compilerHash;
    std::string runtimeHash;
    std::string packageHash;
    std::string rootHash;
    std::vector<RevEvent> events;

    std::string computeRootHash() const;
    bool verifyIntegrity(std::string& error) const;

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

    void setContext(const std::string& functionName, const std::string& callSiteId);
    void pushCausalParent(std::uint64_t eventId);
    void popCausalParent();
    std::uint64_t currentParentEventId() const;

    void registerSimulationHandler(
        const std::string& effectId,
        std::function<std::optional<NirValue>(const std::vector<NirValue>&, std::string&)> handler);

    // Intercepts an external effect call.
    // In Live mode: invokes liveFn directly.
    // In Record mode: invokes liveFn, redacts secrets if needed, journals event.
    // In Replay / Verify mode: NEVER invokes liveFn; looks up next event in journal_,
    // verifies effectId and inputHash, returns recorded NirValue or fails with divergence.
    // In Simulate mode: invokes registered simulation handler or returns recorded event if loaded.
    std::optional<NirValue> interceptEffect(
        const std::string& effectId,
        const std::string& callSiteId,
        const std::vector<NirValue>& args,
        const std::function<std::optional<NirValue>(std::string&)>& liveFn,
        std::string& error);

    // Explicitly observe a custom effect event from user code or std/rev.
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
    std::size_t replayCursor_ = 0;
    std::uint64_t nextSequence_ = 1;
    std::vector<std::uint64_t> causalStack_;
    std::string currentFunction_ = "main";
    std::string currentCallSite_ = "top-level";
    RevDivergence lastDivergence_;
    std::unordered_map<std::string, std::function<std::optional<NirValue>(const std::vector<NirValue>&, std::string&)>> simHandlers_;
};

// Global/thread-active REV session pointer (nullptr when inactive -> zero overhead).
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
std::string revSerializeNirValue(const NirValue& value);
std::optional<NirValue> revDeserializeNirValue(const std::string& payload);
std::string revInferSchema(const std::vector<NirValue>& values);
std::string revRedactText(const std::string& input);
bool revIsSensitiveKey(const std::string& key);
std::string revMapAbiEffectId(const std::string& abiName);

bool writeRevLockFile(const std::filesystem::path& path, const RevLock& lock, std::string& error);
bool readRevLockFile(const std::filesystem::path& path, RevLock& lock, std::string& error);
bool writeRevEffectFile(const std::filesystem::path& path, const std::vector<RevEffectSchema>& schemas, std::string& error);
bool readRevReplayFile(const std::filesystem::path& path, RevReplaySpec& spec, std::string& error);

} // namespace noe
