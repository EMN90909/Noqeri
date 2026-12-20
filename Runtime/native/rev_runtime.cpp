#include "noqeri/rev.hpp"
#include "noqeri/version.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace noe {

namespace {

class RevSha256 {
public:
    RevSha256() { reset(); }
    void update(const unsigned char* data, std::size_t len) {
        for (std::size_t i = 0; i < len; ++i) {
            buffer_[bufferLength_++] = data[i];
            if (bufferLength_ == 64) {
                transform();
                bitLength_ += 512;
                bufferLength_ = 0;
            }
        }
    }
    void update(const std::string& s) {
        update(reinterpret_cast<const unsigned char*>(s.data()), s.size());
    }
    std::string finish() {
        std::size_t i = bufferLength_;
        buffer_[i++] = 0x80;
        if (i > 56) {
            while (i < 64) buffer_[i++] = 0;
            transform();
            i = 0;
        }
        while (i < 56) buffer_[i++] = 0;
        bitLength_ += static_cast<std::uint64_t>(bufferLength_) * 8;
        for (int j = 7; j >= 0; --j) {
            buffer_[i++] = static_cast<unsigned char>((bitLength_ >> (j * 8)) & 0xff);
        }
        transform();
        std::ostringstream out;
        out << std::hex << std::setfill('0');
        for (auto word : state_) out << std::setw(8) << word;
        return out.str();
    }

private:
    static std::uint32_t rotr(std::uint32_t x, std::uint32_t n) { return (x >> n) | (x << (32 - n)); }
    void reset() {
        state_ = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                  0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
        bufferLength_ = 0;
        bitLength_ = 0;
    }
    void transform() {
        static constexpr std::array<std::uint32_t, 64> k = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
        };
        std::uint32_t w[64]{};
        for (std::size_t i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(buffer_[i * 4]) << 24) |
                   (static_cast<std::uint32_t>(buffer_[i * 4 + 1]) << 16) |
                   (static_cast<std::uint32_t>(buffer_[i * 4 + 2]) << 8) |
                   buffer_[i * 4 + 3];
        }
        for (std::size_t i = 16; i < 64; ++i) {
            auto s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            auto s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        auto a = state_[0], b = state_[1], c = state_[2], d = state_[3];
        auto e = state_[4], f = state_[5], g = state_[6], h = state_[7];
        for (std::size_t i = 0; i < 64; ++i) {
            auto s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            auto ch = (e & f) ^ ((~e) & g);
            auto t1 = h + s1 + ch + k[i] + w[i];
            auto s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            auto maj = (a & b) ^ (a & c) ^ (b & c);
            auto t2 = s0 + maj;
            h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
        state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
    }
    std::array<std::uint32_t, 8> state_{};
    std::array<unsigned char, 64> buffer_{};
    std::size_t bufferLength_ = 0;
    std::uint64_t bitLength_ = 0;
};

constexpr char kNqrevMagic[8] = {'N', 'Q', 'R', 'E', 'V', 0x01, 0x00, 0x00};

void writeU32(std::ostream& out, std::uint32_t v) {
    unsigned char b[4] = {
        static_cast<unsigned char>(v & 0xff),
        static_cast<unsigned char>((v >> 8) & 0xff),
        static_cast<unsigned char>((v >> 16) & 0xff),
        static_cast<unsigned char>((v >> 24) & 0xff)
    };
    out.write(reinterpret_cast<const char*>(b), 4);
}

void writeU64(std::ostream& out, std::uint64_t v) {
    unsigned char b[8];
    for (int i = 0; i < 8; ++i) b[i] = static_cast<unsigned char>((v >> (i * 8)) & 0xff);
    out.write(reinterpret_cast<const char*>(b), 8);
}

void writeStr(std::ostream& out, const std::string& s) {
    writeU32(out, static_cast<std::uint32_t>(s.size()));
    if (!s.empty()) out.write(s.data(), static_cast<std::streamsize>(s.size()));
}

bool readU32(std::istream& in, std::uint32_t& v) {
    unsigned char b[4]{};
    if (!in.read(reinterpret_cast<char*>(b), 4)) return false;
    v = static_cast<std::uint32_t>(b[0]) |
        (static_cast<std::uint32_t>(b[1]) << 8) |
        (static_cast<std::uint32_t>(b[2]) << 16) |
        (static_cast<std::uint32_t>(b[3]) << 24);
    return true;
}

bool readU64(std::istream& in, std::uint64_t& v) {
    unsigned char b[8]{};
    if (!in.read(reinterpret_cast<char*>(b), 8)) return false;
    v = 0;
    for (int i = 0; i < 8; ++i) v |= (static_cast<std::uint64_t>(b[i]) << (i * 8));
    return true;
}

bool readStr(std::istream& in, std::string& s) {
    std::uint32_t len = 0;
    if (!readU32(in, len)) return false;
    if (len > 64u * 1024u * 1024u) return false;
    s.resize(len);
    if (len > 0 && !in.read(&s[0], static_cast<std::streamsize>(len))) return false;
    return true;
}

std::string jsonEscape(const std::string& s) {
    std::ostringstream out;
    for (unsigned char c : s) {
        switch (c) {
            case '"': out << "\\\""; break;
            case '\\': out << "\\\\"; break;
            case '\b': out << "\\b"; break;
            case '\f': out << "\\f"; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default:
                if (c < 0x20) {
                    out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c) << std::dec;
                } else {
                    out << static_cast<char>(c);
                }
                break;
        }
    }
    return out.str();
}

const char* policyDecisionName(RevPolicyDecision p) {
    switch (p) {
        case RevPolicyDecision::Allow: return "allow";
        case RevPolicyDecision::Redact: return "redact";
        case RevPolicyDecision::Deny: return "deny";
        case RevPolicyDecision::IdempotentCommit: return "idempotent_commit";
    }
    return "allow";
}

const char* eventStatusName(RevEventStatus s) {
    switch (s) {
        case RevEventStatus::Committed: return "committed";
        case RevEventStatus::Simulated: return "simulated";
        case RevEventStatus::Replayed: return "replayed";
    }
    return "committed";
}

std::string computeEventChainHash(const std::string& prevHash, const RevEvent& ev) {
    RevSha256 sha;
    sha.update(prevHash);
    sha.update("|");
    sha.update(ev.traceId);
    sha.update("|");
    sha.update(std::to_string(ev.sequence));
    sha.update("|");
    sha.update(std::to_string(ev.parentEventId));
    sha.update("|");
    sha.update(ev.effectId);
    sha.update("|");
    sha.update(ev.callSiteId);
    sha.update("|");
    sha.update(ev.inputHash);
    sha.update("|");
    sha.update(ev.inputPayload);
    sha.update("|");
    sha.update(ev.resultHash);
    sha.update("|");
    sha.update(ev.resultPayload);
    sha.update("|");
    sha.update(std::to_string(ev.clockMs));
    sha.update("|");
    sha.update(ev.failureState);
    sha.update("|");
    sha.update(policyDecisionName(ev.policyDecision));
    return sha.finish();
}

thread_local RevSession* g_activeRevSession = nullptr;

} // namespace

RevSession* activeRevSession() { return g_activeRevSession; }
void setActiveRevSession(RevSession* session) { g_activeRevSession = session; }

const char* revModeName(RevMode mode) {
    switch (mode) {
        case RevMode::Live: return "live";
        case RevMode::Record: return "record";
        case RevMode::Replay: return "replay";
        case RevMode::Simulate: return "simulate";
        case RevMode::Verify: return "verify";
    }
    return "live";
}

std::optional<RevMode> parseRevMode(const std::string& text) {
    if (text == "live") return RevMode::Live;
    if (text == "record") return RevMode::Record;
    if (text == "replay") return RevMode::Replay;
    if (text == "simulate") return RevMode::Simulate;
    if (text == "verify") return RevMode::Verify;
    return std::nullopt;
}

std::string revSha256Hex(const std::string& data) {
    RevSha256 sha;
    sha.update(data);
    return sha.finish();
}

std::string revSerializeNirValue(const NirValue& value) {
    if (std::holds_alternative<std::monostate>(value)) return "null:";
    if (std::holds_alternative<bool>(value)) return std::get<bool>(value) ? "bool:true" : "bool:false";
    if (std::holds_alternative<std::int64_t>(value)) return "int:" + std::to_string(std::get<std::int64_t>(value));
    if (std::holds_alternative<double>(value)) {
        std::ostringstream out;
        out << std::setprecision(17) << std::get<double>(value);
        return "float:" + out.str();
    }
    if (std::holds_alternative<std::string>(value)) return "str:" + std::get<std::string>(value);
    return "null:";
}

std::optional<NirValue> revDeserializeNirValue(const std::string& payload) {
    if (payload == "null:") return NirValue(std::monostate{});
    if (payload == "bool:true") return NirValue(true);
    if (payload == "bool:false") return NirValue(false);
    if (payload.rfind("int:", 0) == 0) {
        try {
            return NirValue(static_cast<std::int64_t>(std::stoll(payload.substr(4))));
        } catch (...) {
            return std::nullopt;
        }
    }
    if (payload.rfind("float:", 0) == 0) {
        try {
            return NirValue(std::stod(payload.substr(6)));
        } catch (...) {
            return std::nullopt;
        }
    }
    if (payload.rfind("str:", 0) == 0) {
        return NirValue(payload.substr(4));
    }
    return std::nullopt;
}

std::string revInferSchema(const std::vector<NirValue>& values) {
    std::string out = "(";
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) out += ",";
        const auto& v = values[i];
        if (std::holds_alternative<std::monostate>(v)) out += "null";
        else if (std::holds_alternative<bool>(v)) out += "bool";
        else if (std::holds_alternative<std::int64_t>(v)) out += "int";
        else if (std::holds_alternative<double>(v)) out += "float";
        else if (std::holds_alternative<std::string>(v)) out += "string";
        else out += "unknown";
    }
    out += ")";
    return out;
}

bool revIsSensitiveKey(const std::string& key) {
    std::string lower;
    lower.reserve(key.size());
    for (unsigned char c : key) lower.push_back(static_cast<char>(std::tolower(c)));
    static constexpr const char* kSensitive[] = {
        "password", "passwd", "secret", "token", "api_key", "apikey",
        "authorization", "bearer", "card", "cvv", "ssn", "private_key", "credential"
    };
    for (const char* pat : kSensitive) {
        if (lower.find(pat) != std::string::npos) return true;
    }
    return false;
}

std::string revRedactText(const std::string& input) {
    std::string lower;
    lower.reserve(input.size());
    for (unsigned char c : input) lower.push_back(static_cast<char>(std::tolower(c)));
    if (revIsSensitiveKey(lower)) {
        return "[REDACTED:sha256:" + revSha256Hex(input).substr(0, 12) + "]";
    }
    return input;
}

std::string revMapAbiEffectId(const std::string& abiName) {
    if (abiName == "clockMillis" || abiName == "nowMillis" || abiName == "sleepMillis") {
        return "Clock." + abiName;
    }
    if (abiName == "rand" || abiName == "randInt" || abiName == "randomBytes" || abiName == "uuid") {
        return "Random." + abiName;
    }
    if (abiName.rfind("file", 0) == 0 || abiName == "readFile" || abiName == "writeFile" ||
        abiName == "appendFile" || abiName == "fileExists" || abiName == "removeFile" ||
        abiName == "listDir" || abiName == "mkdir") {
        return "FileSystem." + abiName;
    }
    if (abiName.rfind("http", 0) == 0 || abiName.rfind("fetch", 0) == 0 ||
        abiName.rfind("ws", 0) == 0 || abiName.rfind("socket", 0) == 0) {
        return "Network." + abiName;
    }
    if (abiName.rfind("db", 0) == 0 || abiName.rfind("sql", 0) == 0 || abiName.rfind("noqeridb", 0) == 0) {
        return "Database." + abiName;
    }
    if (abiName.rfind("env", 0) == 0 || abiName == "getEnv" || abiName == "setEnv") {
        return "Environment." + abiName;
    }
    if (abiName.rfind("mcp", 0) == 0) {
        return "MCP." + abiName;
    }
    if (abiName == "print" || abiName == "println" || abiName == "eprint" || abiName == "readLine") {
        return "Console." + abiName;
    }
    return "NativeABI." + abiName;
}

std::string RevJournal::computeRootHash() const {
    std::string acc = revSha256Hex(traceId + "|" + compilerHash + "|" + runtimeHash + "|" + packageHash);
    for (const auto& ev : events) {
        acc = computeEventChainHash(acc, ev);
    }
    return acc;
}

bool RevJournal::verifyIntegrity(std::string& error) const {
    std::string acc = revSha256Hex(traceId + "|" + compilerHash + "|" + runtimeHash + "|" + packageHash);
    for (std::size_t i = 0; i < events.size(); ++i) {
        const auto& ev = events[i];
        if (ev.sequence != i + 1) {
            error = "REV integrity error: non-contiguous sequence at index " + std::to_string(i) +
                    " (expected " + std::to_string(i + 1) + ", got " + std::to_string(ev.sequence) + ")";
            return false;
        }
        std::string expectedHash = computeEventChainHash(acc, ev);
        if (ev.eventHash != expectedHash) {
            error = "REV integrity error: hash mismatch at sequence " + std::to_string(ev.sequence);
            return false;
        }
        acc = expectedHash;
    }
    if (!rootHash.empty() && acc != rootHash) {
        error = "REV integrity error: root hash mismatch (expected " + rootHash + ", computed " + acc + ")";
        return false;
    }
    return true;
}

bool RevJournal::writeBinary(const std::filesystem::path& path, std::string& error) const {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "failed to open .nqrev file for writing: " + path.string();
        return false;
    }
    out.write(kNqrevMagic, sizeof(kNqrevMagic));
    writeStr(out, formatVersion);
    writeStr(out, traceId);
    writeStr(out, executionId);
    writeStr(out, parentTraceId);
    writeU64(out, forkedAtSequence);
    writeStr(out, compilerHash);
    writeStr(out, runtimeHash);
    writeStr(out, packageHash);
    const std::string computedRoot = rootHash.empty() ? computeRootHash() : rootHash;
    writeStr(out, computedRoot);
    writeU64(out, static_cast<std::uint64_t>(events.size()));

    for (const auto& ev : events) {
        writeStr(out, ev.traceId);
        writeStr(out, ev.executionId);
        writeU64(out, ev.parentEventId);
        writeU64(out, ev.sequence);
        writeStr(out, ev.effectId);
        writeStr(out, ev.callSiteId);
        writeStr(out, ev.packageHash);
        writeStr(out, ev.moduleHash);
        writeStr(out, ev.functionName);
        writeStr(out, ev.compilerHash);
        writeStr(out, ev.runtimeHash);
        writeStr(out, ev.inputSchema);
        writeStr(out, ev.inputHash);
        writeStr(out, ev.inputPayload);
        writeStr(out, ev.resultSchema);
        writeStr(out, ev.resultPayload);
        writeStr(out, ev.resultHash);
        writeU64(out, static_cast<std::uint64_t>(ev.clockMs));
        writeStr(out, ev.schedulerDecision);
        writeU32(out, ev.retryAttempt);
        writeStr(out, ev.failureState);
        writeU32(out, static_cast<std::uint32_t>(ev.policyDecision));
        writeU32(out, static_cast<std::uint32_t>(ev.status));
        writeStr(out, ev.eventHash);
    }

    if (!out.good()) {
        error = "I/O error writing .nqrev file: " + path.string();
        return false;
    }
    return true;
}

bool RevJournal::readBinary(const std::filesystem::path& path, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "failed to open .nqrev file: " + path.string();
        return false;
    }
    char magic[8]{};
    if (!in.read(magic, sizeof(magic))) {
        error = "truncated .nqrev header";
        return false;
    }
    for (int i = 0; i < 8; ++i) {
        if (magic[i] != kNqrevMagic[i]) {
            error = "invalid .nqrev magic header";
            return false;
        }
    }
    std::uint64_t count = 0;
    if (!readStr(in, formatVersion) ||
        !readStr(in, traceId) ||
        !readStr(in, executionId) ||
        !readStr(in, parentTraceId) ||
        !readU64(in, forkedAtSequence) ||
        !readStr(in, compilerHash) ||
        !readStr(in, runtimeHash) ||
        !readStr(in, packageHash) ||
        !readStr(in, rootHash) ||
        !readU64(in, count)) {
        error = "corrupted .nqrev metadata";
        return false;
    }
    if (count > 10000000ULL) {
        error = "unbounded .nqrev event count";
        return false;
    }
    events.clear();
    events.reserve(static_cast<std::size_t>(count));
    for (std::uint64_t i = 0; i < count; ++i) {
        RevEvent ev;
        std::uint64_t clockU64 = 0;
        std::uint32_t policyU32 = 0;
        std::uint32_t statusU32 = 0;
        if (!readStr(in, ev.traceId) ||
            !readStr(in, ev.executionId) ||
            !readU64(in, ev.parentEventId) ||
            !readU64(in, ev.sequence) ||
            !readStr(in, ev.effectId) ||
            !readStr(in, ev.callSiteId) ||
            !readStr(in, ev.packageHash) ||
            !readStr(in, ev.moduleHash) ||
            !readStr(in, ev.functionName) ||
            !readStr(in, ev.compilerHash) ||
            !readStr(in, ev.runtimeHash) ||
            !readStr(in, ev.inputSchema) ||
            !readStr(in, ev.inputHash) ||
            !readStr(in, ev.inputPayload) ||
            !readStr(in, ev.resultSchema) ||
            !readStr(in, ev.resultPayload) ||
            !readStr(in, ev.resultHash) ||
            !readU64(in, clockU64) ||
            !readStr(in, ev.schedulerDecision) ||
            !readU32(in, ev.retryAttempt) ||
            !readStr(in, ev.failureState) ||
            !readU32(in, policyU32) ||
            !readU32(in, statusU32) ||
            !readStr(in, ev.eventHash)) {
            error = "truncated .nqrev event at index " + std::to_string(i);
            return false;
        }
        ev.clockMs = static_cast<std::int64_t>(clockU64);
        ev.policyDecision = static_cast<RevPolicyDecision>(policyU32);
        ev.status = static_cast<RevEventStatus>(statusU32);
        events.push_back(std::move(ev));
    }
    return verifyIntegrity(error);
}

std::string RevJournal::toJson() const {
    std::ostringstream out;
    out << "{\n"
        << "  \"format_version\": \"" << jsonEscape(formatVersion) << "\",\n"
        << "  \"trace_id\": \"" << jsonEscape(traceId) << "\",\n"
        << "  \"execution_id\": \"" << jsonEscape(executionId) << "\",\n"
        << "  \"parent_trace_id\": \"" << jsonEscape(parentTraceId) << "\",\n"
        << "  \"forked_at_sequence\": " << forkedAtSequence << ",\n"
        << "  \"compiler_hash\": \"" << jsonEscape(compilerHash) << "\",\n"
        << "  \"runtime_hash\": \"" << jsonEscape(runtimeHash) << "\",\n"
        << "  \"package_hash\": \"" << jsonEscape(packageHash) << "\",\n"
        << "  \"root_hash\": \"" << jsonEscape(rootHash.empty() ? computeRootHash() : rootHash) << "\",\n"
        << "  \"event_count\": " << events.size() << ",\n"
        << "  \"events\": [\n";
    for (std::size_t i = 0; i < events.size(); ++i) {
        const auto& ev = events[i];
        out << "    {\n"
            << "      \"trace_id\": \"" << jsonEscape(ev.traceId) << "\",\n"
            << "      \"execution_id\": \"" << jsonEscape(ev.executionId) << "\",\n"
            << "      \"parent_event_id\": " << ev.parentEventId << ",\n"
            << "      \"sequence\": " << ev.sequence << ",\n"
            << "      \"effect_id\": \"" << jsonEscape(ev.effectId) << "\",\n"
            << "      \"call_site_id\": \"" << jsonEscape(ev.callSiteId) << "\",\n"
            << "      \"function_name\": \"" << jsonEscape(ev.functionName) << "\",\n"
            << "      \"input_schema\": \"" << jsonEscape(ev.inputSchema) << "\",\n"
            << "      \"input_hash\": \"" << jsonEscape(ev.inputHash) << "\",\n"
            << "      \"input_payload\": \"" << jsonEscape(ev.inputPayload) << "\",\n"
            << "      \"result_schema\": \"" << jsonEscape(ev.resultSchema) << "\",\n"
            << "      \"result_payload\": \"" << jsonEscape(ev.resultPayload) << "\",\n"
            << "      \"result_hash\": \"" << jsonEscape(ev.resultHash) << "\",\n"
            << "      \"clock_ms\": " << ev.clockMs << ",\n"
            << "      \"scheduler_decision\": \"" << jsonEscape(ev.schedulerDecision) << "\",\n"
            << "      \"retry_attempt\": " << ev.retryAttempt << ",\n"
            << "      \"failure_state\": \"" << jsonEscape(ev.failureState) << "\",\n"
            << "      \"policy_decision\": \"" << policyDecisionName(ev.policyDecision) << "\",\n"
            << "      \"status\": \"" << eventStatusName(ev.status) << "\",\n"
            << "      \"event_hash\": \"" << jsonEscape(ev.eventHash) << "\"\n"
            << "    }" << (i + 1 < events.size() ? "," : "") << "\n";
    }
    out << "  ]\n}\n";
    return out.str();
}

bool RevJournal::writeJson(const std::filesystem::path& path, std::string& error) const {
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        error = "failed to open .nqrev.json for writing: " + path.string();
        return false;
    }
    out << toJson();
    if (!out.good()) {
        error = "I/O error writing .nqrev.json: " + path.string();
        return false;
    }
    return true;
}

RevJournal RevJournal::forkAt(std::uint64_t sequence, const std::string& newTraceId) const {
    RevJournal forked;
    forked.formatVersion = formatVersion;
    forked.parentTraceId = traceId;
    forked.forkedAtSequence = sequence;
    forked.traceId = newTraceId.empty()
        ? ("fork-" + revSha256Hex(traceId + ":" + std::to_string(sequence)).substr(0, 16))
        : newTraceId;
    forked.executionId = "exec-" + forked.traceId;
    forked.compilerHash = compilerHash;
    forked.runtimeHash = runtimeHash;
    forked.packageHash = packageHash;

    std::string acc = revSha256Hex(forked.traceId + "|" + forked.compilerHash + "|" + forked.runtimeHash + "|" + forked.packageHash);
    for (const auto& ev : events) {
        if (ev.sequence > sequence) break;
        RevEvent copy = ev;
        copy.traceId = forked.traceId;
        copy.executionId = forked.executionId;
        copy.eventHash = computeEventChainHash(acc, copy);
        acc = copy.eventHash;
        forked.events.push_back(std::move(copy));
    }
    forked.rootHash = acc;
    return forked;
}

RevDivergence RevJournal::diff(const RevJournal& expected, const RevJournal& actual) {
    RevDivergence d;
    const std::size_t n = std::min(expected.events.size(), actual.events.size());
    for (std::size_t i = 0; i < n; ++i) {
        const auto& e = expected.events[i];
        const auto& a = actual.events[i];
        if (e.effectId != a.effectId || e.inputHash != a.inputHash || e.resultHash != a.resultHash) {
            d.diverged = true;
            d.sequence = e.sequence;
            d.parentEventId = e.parentEventId;
            d.expectedEffectId = e.effectId;
            d.actualEffectId = a.effectId;
            d.expectedInputHash = e.inputHash;
            d.actualInputHash = a.inputHash;
            if (e.effectId != a.effectId) {
                d.reason = "effect mismatch at sequence " + std::to_string(e.sequence) +
                           ": expected '" + e.effectId + "', got '" + a.effectId + "'";
            } else if (e.inputHash != a.inputHash) {
                d.reason = "input hash mismatch at sequence " + std::to_string(e.sequence) +
                           " for effect '" + e.effectId + "'";
            } else {
                d.reason = "result hash mismatch at sequence " + std::to_string(e.sequence) +
                           " for effect '" + e.effectId + "'";
            }
            return d;
        }
    }
    if (expected.events.size() != actual.events.size()) {
        d.diverged = true;
        d.sequence = static_cast<std::uint64_t>(n + 1);
        d.reason = "event count mismatch: expected " + std::to_string(expected.events.size()) +
                   ", got " + std::to_string(actual.events.size());
    }
    return d;
}

RevSession::RevSession(RevMode mode) : mode_(mode) {
    const auto nowNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    journal_.traceId = "trace-" + revSha256Hex("noqeri-rev-" + std::to_string(nowNs)).substr(0, 16);
    journal_.executionId = "exec-" + journal_.traceId;
    journal_.compilerHash = revSha256Hex(std::string("noqeri-") + NOQERI_COMPILER_VERSION);
    journal_.runtimeHash = revSha256Hex("noqeri-rev-rt-v1");
    journal_.packageHash = "local";
    journal_.rootHash = journal_.computeRootHash();
}

void RevSession::setContext(const std::string& functionName, const std::string& callSiteId) {
    currentFunction_ = functionName;
    currentCallSite_ = callSiteId;
}

void RevSession::pushCausalParent(std::uint64_t eventId) { causalStack_.push_back(eventId); }
void RevSession::popCausalParent() { if (!causalStack_.empty()) causalStack_.pop_back(); }
std::uint64_t RevSession::currentParentEventId() const {
    return causalStack_.empty() ? 0 : causalStack_.back();
}

void RevSession::registerSimulationHandler(
    const std::string& effectId,
    std::function<std::optional<NirValue>(const std::vector<NirValue>&, std::string&)> handler) {
    simHandlers_[effectId] = std::move(handler);
}

std::optional<NirValue> RevSession::interceptEffect(
    const std::string& effectId,
    const std::string& callSiteId,
    const std::vector<NirValue>& args,
    const std::function<std::optional<NirValue>(std::string&)>& liveFn,
    std::string& error) {
    if (mode_ == RevMode::Live) {
        return liveFn(error);
    }

    std::string rawInput;
    bool sensitive = revIsSensitiveKey(effectId) || revIsSensitiveKey(callSiteId);
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i > 0) rawInput += "|";
        std::string s = revSerializeNirValue(args[i]);
        if (revIsSensitiveKey(s)) sensitive = true;
        rawInput += s;
    }
    const std::string inputHash = revSha256Hex(rawInput);
    const std::string inputSchema = revInferSchema(args);

    if (mode_ == RevMode::Replay || mode_ == RevMode::Verify) {
        // Silent fallback from replay to live is strictly forbidden.
        if (replayCursor_ >= journal_.events.size()) {
            lastDivergence_ = RevDivergence{
                true,
                static_cast<std::uint64_t>(replayCursor_ + 1),
                currentParentEventId(),
                "<eof>",
                effectId,
                "",
                inputHash,
                "REV replay divergence: trace exhausted at sequence " + std::to_string(replayCursor_ + 1) +
                " while executing '" + effectId + "' (silent live fallback forbidden)"
            };
            error = lastDivergence_.reason;
            return std::nullopt;
        }
        const RevEvent& expected = journal_.events[replayCursor_];
        if (expected.effectId != effectId || expected.inputHash != inputHash) {
            lastDivergence_ = RevDivergence{
                true,
                expected.sequence,
                expected.parentEventId,
                expected.effectId,
                effectId,
                expected.inputHash,
                inputHash,
                "REV replay divergence at sequence " + std::to_string(expected.sequence) +
                " (parent=" + std::to_string(expected.parentEventId) + "): expected effect '" +
                expected.effectId + "' (" + expected.inputHash.substr(0, 8) + "), got '" +
                effectId + "' (" + inputHash.substr(0, 8) + ")"
            };
            error = lastDivergence_.reason;
            return std::nullopt;
        }
        ++replayCursor_;
        if (!expected.failureState.empty()) {
            error = expected.failureState;
            return std::nullopt;
        }
        auto val = revDeserializeNirValue(expected.resultPayload);
        if (!val.has_value()) {
            error = "REV replay error: invalid recorded result payload at sequence " + std::to_string(expected.sequence);
            return std::nullopt;
        }
        return val;
    }

    if (mode_ == RevMode::Simulate) {
        auto it = simHandlers_.find(effectId);
        if (it != simHandlers_.end()) {
            return it->second(args, error);
        }
        if (replayCursor_ < journal_.events.size() && journal_.events[replayCursor_].effectId == effectId) {
            const RevEvent& expected = journal_.events[replayCursor_++];
            return revDeserializeNirValue(expected.resultPayload);
        }
        error = "REV simulate error: no simulation handler or recorded event for '" + effectId + "'";
        return std::nullopt;
    }

    // Record mode
    std::string liveErr;
    auto res = liveFn(liveErr);

    RevEvent ev;
    ev.traceId = journal_.traceId;
    ev.executionId = journal_.executionId;
    ev.parentEventId = currentParentEventId();
    ev.sequence = nextSequence_++;
    ev.effectId = effectId;
    ev.callSiteId = callSiteId.empty() ? currentCallSite_ : callSiteId;
    ev.packageHash = journal_.packageHash;
    ev.moduleHash = "main";
    ev.functionName = currentFunction_;
    ev.compilerHash = journal_.compilerHash;
    ev.runtimeHash = journal_.runtimeHash;
    ev.inputSchema = inputSchema;
    ev.inputHash = inputHash;
    ev.inputPayload = sensitive ? revRedactText(rawInput) : rawInput;
    ev.policyDecision = sensitive ? RevPolicyDecision::Redact : RevPolicyDecision::Allow;
    ev.status = RevEventStatus::Committed;
    ev.schedulerDecision = "seq";
    ev.clockMs = static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());

    if (res.has_value()) {
        const std::string ser = revSerializeNirValue(*res);
        ev.resultSchema = revInferSchema({*res});
        ev.resultPayload = sensitive ? revRedactText(ser) : ser;
        ev.resultHash = revSha256Hex(ser);
    } else {
        ev.failureState = liveErr;
        ev.resultSchema = "error";
        ev.resultHash = revSha256Hex(liveErr);
    }

    const std::string prevHash = journal_.events.empty()
        ? revSha256Hex(journal_.traceId + "|" + journal_.compilerHash + "|" + journal_.runtimeHash + "|" + journal_.packageHash)
        : journal_.events.back().eventHash;
    ev.eventHash = computeEventChainHash(prevHash, ev);
    journal_.events.push_back(std::move(ev));
    journal_.rootHash = journal_.events.back().eventHash;

    if (!res.has_value()) {
        error = liveErr;
    }
    return res;
}

std::uint64_t RevSession::recordCustomObservation(
    const std::string& effectId,
    const std::string& inputPayload,
    const std::string& resultPayload,
    const std::string& policy) {
    RevEvent ev;
    ev.traceId = journal_.traceId;
    ev.executionId = journal_.executionId;
    ev.parentEventId = currentParentEventId();
    ev.sequence = nextSequence_++;
    ev.effectId = effectId;
    ev.callSiteId = currentCallSite_;
    ev.packageHash = journal_.packageHash;
    ev.moduleHash = "main";
    ev.functionName = currentFunction_;
    ev.compilerHash = journal_.compilerHash;
    ev.runtimeHash = journal_.runtimeHash;
    ev.inputSchema = "(string)";
    const std::string serIn = "str:" + inputPayload;
    const std::string serRes = "str:" + resultPayload;
    ev.inputHash = revSha256Hex(serIn);
    bool redact = (policy == "redact") || revIsSensitiveKey(inputPayload) || revIsSensitiveKey(effectId);
    ev.inputPayload = redact ? revRedactText(serIn) : serIn;
    ev.resultSchema = "(string)";
    ev.resultPayload = redact ? revRedactText(serRes) : serRes;
    ev.resultHash = revSha256Hex(serRes);
    ev.policyDecision = redact ? RevPolicyDecision::Redact : RevPolicyDecision::Allow;
    ev.status = (mode_ == RevMode::Replay || mode_ == RevMode::Verify)
        ? RevEventStatus::Replayed
        : (mode_ == RevMode::Simulate ? RevEventStatus::Simulated : RevEventStatus::Committed);
    ev.schedulerDecision = "seq";
    ev.clockMs = static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());

    const std::string prevHash = journal_.events.empty()
        ? revSha256Hex(journal_.traceId + "|" + journal_.compilerHash + "|" + journal_.runtimeHash + "|" + journal_.packageHash)
        : journal_.events.back().eventHash;
    ev.eventHash = computeEventChainHash(prevHash, ev);
    const std::uint64_t seq = ev.sequence;
    journal_.events.push_back(std::move(ev));
    journal_.rootHash = journal_.events.back().eventHash;
    return seq;
}

bool RevSession::writeProof(const std::filesystem::path& path, bool matched, const std::string& details, std::string& error) const {
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        error = "failed to write .nqproof file: " + path.string();
        return false;
    }
    out << "{\n"
        << "  \"format\": \"nqproof-v1\",\n"
        << "  \"trace_id\": \"" << jsonEscape(journal_.traceId) << "\",\n"
        << "  \"root_hash\": \"" << jsonEscape(journal_.rootHash) << "\",\n"
        << "  \"events_total\": " << journal_.events.size() << ",\n"
        << "  \"events_replayed\": " << replayCursor_ << ",\n"
        << "  \"matched\": " << (matched ? "true" : "false") << ",\n"
        << "  \"details\": \"" << jsonEscape(details) << "\"\n"
        << "}\n";
    return out.good();
}

bool writeRevLockFile(const std::filesystem::path& path, const RevLock& lock, std::string& error) {
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        error = "failed to write .nqrev.lock: " + path.string();
        return false;
    }
    out << "schema_version = \"" << lock.schemaVersion << "\"\n"
        << "compiler_hash = \"" << lock.compilerHash << "\"\n"
        << "runtime_hash = \"" << lock.runtimeHash << "\"\n"
        << "package_hash = \"" << lock.packageHash << "\"\n"
        << "effect_schema_hash = \"" << lock.effectSchemaHash << "\"\n"
        << "root_trace_hash = \"" << lock.rootTraceHash << "\"\n";
    return out.good();
}

bool readRevLockFile(const std::filesystem::path& path, RevLock& lock, std::string& error) {
    std::ifstream in(path);
    if (!in) {
        error = "failed to open .nqrev.lock: " + path.string();
        return false;
    }
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);
        auto trim = [](std::string& s) {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '"')) s.erase(s.begin());
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '"')) s.pop_back();
        };
        trim(key);
        trim(val);
        if (key == "schema_version") lock.schemaVersion = val;
        else if (key == "compiler_hash") lock.compilerHash = val;
        else if (key == "runtime_hash") lock.runtimeHash = val;
        else if (key == "package_hash") lock.packageHash = val;
        else if (key == "effect_schema_hash") lock.effectSchemaHash = val;
        else if (key == "root_trace_hash") lock.rootTraceHash = val;
    }
    return true;
}

bool writeRevEffectFile(const std::filesystem::path& path, const std::vector<RevEffectSchema>& schemas, std::string& error) {
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        error = "failed to write .nqeffect file: " + path.string();
        return false;
    }
    out << "{\n  \"format\": \"nqeffect-v1\",\n  \"effects\": [\n";
    for (std::size_t i = 0; i < schemas.size(); ++i) {
        const auto& s = schemas[i];
        out << "    {\n"
            << "      \"name\": \"" << jsonEscape(s.name) << "\",\n"
            << "      \"version\": \"" << jsonEscape(s.version) << "\",\n"
            << "      \"schema_hash\": \"" << jsonEscape(s.schemaHash) << "\",\n"
            << "      \"operations\": [\n";
        for (std::size_t j = 0; j < s.operations.size(); ++j) {
            const auto& op = s.operations[j];
            out << "        {\"name\": \"" << jsonEscape(op.name) << "\", \"params\": [";
            for (std::size_t k = 0; k < op.paramTypes.size(); ++k) {
                out << "\"" << jsonEscape(op.paramTypes[k]) << "\"" << (k + 1 < op.paramTypes.size() ? ", " : "");
            }
            out << "], \"return\": \"" << jsonEscape(op.returnType) << "\"}"
                << (j + 1 < s.operations.size() ? "," : "") << "\n";
        }
        out << "      ]\n    }" << (i + 1 < schemas.size() ? "," : "") << "\n";
    }
    out << "  ]\n}\n";
    return out.good();
}

bool readRevReplayFile(const std::filesystem::path& path, RevReplaySpec& spec, std::string& error) {
    std::ifstream in(path);
    if (!in) {
        error = "failed to open .nqreplay file: " + path.string();
        return false;
    }
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);
        auto trim = [](std::string& s) {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '"')) s.erase(s.begin());
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '"')) s.pop_back();
        };
        trim(key);
        trim(val);
        if (key == "job_name") spec.jobName = val;
        else if (key == "trace") spec.tracePath = val;
        else if (key == "program") spec.programPath = val;
        else if (key == "lock") spec.lockPath = val;
        else if (key == "proof_out") spec.proofOutPath = val;
        else if (key == "mode") spec.mode = val;
        else if (key == "strict_lock") spec.strictLock = (val == "true" || val == "1");
    }
    if (spec.tracePath.empty()) {
        error = ".nqreplay missing required 'trace' field";
        return false;
    }
    return true;
}

} // namespace noe
