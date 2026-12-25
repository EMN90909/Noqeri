#include "noqeri/rev.hpp"
#include "noqeri/version.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#elif defined(__linux__) && !defined(__ANDROID__)
#include <cerrno>
#include <sys/random.h>
#endif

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
    std::array<unsigned char, 32> finishBytes() {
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
        std::array<unsigned char, 32> out{};
        for (std::size_t w = 0; w < 8; ++w) {
            out[w * 4] = static_cast<unsigned char>((state_[w] >> 24) & 0xff);
            out[w * 4 + 1] = static_cast<unsigned char>((state_[w] >> 16) & 0xff);
            out[w * 4 + 2] = static_cast<unsigned char>((state_[w] >> 8) & 0xff);
            out[w * 4 + 3] = static_cast<unsigned char>(state_[w] & 0xff);
        }
        return out;
    }
    std::string finish() {
        auto bytes = finishBytes();
        std::ostringstream out;
        out << std::hex << std::setfill('0');
        for (unsigned char b : bytes) out << std::setw(2) << static_cast<unsigned>(b);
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

std::string toHex(const unsigned char* data, std::size_t len) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (std::size_t i = 0; i < len; ++i) out << std::setw(2) << static_cast<unsigned>(data[i]);
    return out.str();
}

bool fromHex(const std::string& hex, std::vector<unsigned char>& out) {
    if (hex.size() % 2 != 0) return false;
    out.clear();
    out.reserve(hex.size() / 2);
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        int hi = nibble(hex[i]), lo = nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<unsigned char>((hi << 4) | lo));
    }
    return true;
}

std::array<unsigned char, 32> hmacSha256Bytes(const std::string& key, const std::string& data) {
    std::array<unsigned char, 64> kPad{};
    if (key.size() > 64) {
        RevSha256 s;
        s.update(key);
        auto hashed = s.finishBytes();
        std::memcpy(kPad.data(), hashed.data(), 32);
    } else {
        std::memcpy(kPad.data(), key.data(), key.size());
    }
    std::array<unsigned char, 64> ipad{}, opad{};
    for (std::size_t i = 0; i < 64; ++i) {
        ipad[i] = kPad[i] ^ 0x36;
        opad[i] = kPad[i] ^ 0x5c;
    }
    RevSha256 inner;
    inner.update(ipad.data(), 64);
    inner.update(data);
    auto innerHash = inner.finishBytes();

    RevSha256 outer;
    outer.update(opad.data(), 64);
    outer.update(innerHash.data(), 32);
    return outer.finishBytes();
}

bool constantTimeEquals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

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

std::string journalBaseSeed(const RevJournal& j) {
    return revSha256Hex(j.traceId + "|" + j.tenantId + "|" + j.compilerHash + "|" + j.runtimeHash + "|" + j.packageHash);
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

std::string revHmacSha256Hex(const std::string& key, const std::string& data) {
    auto bytes = hmacSha256Bytes(key, data);
    return toHex(bytes.data(), bytes.size());
}

namespace {

inline std::uint32_t load32LE(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

inline void store32LE(unsigned char* p, std::uint32_t v) {
    p[0] = static_cast<unsigned char>(v & 0xff);
    p[1] = static_cast<unsigned char>((v >> 8) & 0xff);
    p[2] = static_cast<unsigned char>((v >> 16) & 0xff);
    p[3] = static_cast<unsigned char>((v >> 24) & 0xff);
}

inline void store64LE(unsigned char* p, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<unsigned char>((v >> (i * 8)) & 0xff);
}

inline std::uint32_t rotl32(std::uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

inline void quarterRound(std::uint32_t& a, std::uint32_t& b, std::uint32_t& c, std::uint32_t& d) {
    a += b; d = rotl32(d ^ a, 16);
    c += d; b = rotl32(b ^ c, 12);
    a += b; d = rotl32(d ^ a, 8);
    c += d; b = rotl32(b ^ c, 7);
}

void chacha20Block(const std::array<unsigned char, 32>& key, std::uint32_t counter,
                   const std::array<unsigned char, 12>& nonce, std::array<unsigned char, 64>& out) {
    std::uint32_t state[16] = {
        0x61707865u, 0x3320646eu, 0x79622d32u, 0x6b206574u,
        load32LE(&key[0]), load32LE(&key[4]), load32LE(&key[8]), load32LE(&key[12]),
        load32LE(&key[16]), load32LE(&key[20]), load32LE(&key[24]), load32LE(&key[28]),
        counter, load32LE(&nonce[0]), load32LE(&nonce[4]), load32LE(&nonce[8])
    };
    std::uint32_t x[16];
    std::memcpy(x, state, sizeof(x));
    for (int i = 0; i < 10; ++i) {
        quarterRound(x[0], x[4], x[8], x[12]);
        quarterRound(x[1], x[5], x[9], x[13]);
        quarterRound(x[2], x[6], x[10], x[14]);
        quarterRound(x[3], x[7], x[11], x[15]);
        quarterRound(x[0], x[5], x[10], x[15]);
        quarterRound(x[1], x[6], x[11], x[12]);
        quarterRound(x[2], x[7], x[8], x[13]);
        quarterRound(x[3], x[4], x[9], x[14]);
    }
    for (int i = 0; i < 16; ++i) store32LE(&out[i * 4], x[i] + state[i]);
}

void chacha20Xor(const std::array<unsigned char, 32>& key, std::uint32_t counter,
                 const std::array<unsigned char, 12>& nonce,
                 const unsigned char* in, unsigned char* out, std::size_t len) {
    std::array<unsigned char, 64> block{};
    std::size_t offset = 0;
    while (offset < len) {
        chacha20Block(key, counter++, nonce, block);
        std::size_t chunk = std::min<std::size_t>(64, len - offset);
        for (std::size_t i = 0; i < chunk; ++i) out[offset + i] = in[offset + i] ^ block[i];
        offset += chunk;
    }
}

// Poly1305 (RFC 8439) using 32-bit limbs (5 x 26-bit)
void poly1305Mac(const unsigned char key32[32], const unsigned char* msg, std::size_t len, unsigned char tag[16]) {
    std::uint32_t r0 = load32LE(key32 + 0) & 0x3ffffffu;
    std::uint32_t r1 = (load32LE(key32 + 3) >> 2) & 0x3ffff03u;
    std::uint32_t r2 = (load32LE(key32 + 6) >> 4) & 0x3ffc0ffu;
    std::uint32_t r3 = (load32LE(key32 + 9) >> 6) & 0x3f03fffu;
    std::uint32_t r4 = (load32LE(key32 + 12) >> 8) & 0x00fffffu;

    std::uint32_t s1 = r1 * 5, s2 = r2 * 5, s3 = r3 * 5, s4 = r4 * 5;
    std::uint32_t h0 = 0, h1 = 0, h2 = 0, h3 = 0, h4 = 0;

    std::size_t offset = 0;
    while (offset < len) {
        unsigned char block[17]{};
        std::size_t chunk = std::min<std::size_t>(16, len - offset);
        std::memcpy(block, msg + offset, chunk);
        block[chunk] = 1;
        offset += chunk;

        h0 += load32LE(block + 0) & 0x3ffffffu;
        h1 += (load32LE(block + 3) >> 2) & 0x3ffffffu;
        h2 += (load32LE(block + 6) >> 4) & 0x3ffffffu;
        h3 += (load32LE(block + 9) >> 6) & 0x3ffffffu;
        h4 += (load32LE(block + 12) >> 8) | ((static_cast<std::uint32_t>(block[16])) << 24);

        std::uint64_t d0 = std::uint64_t(h0) * r0 + std::uint64_t(h1) * s4 + std::uint64_t(h2) * s3 + std::uint64_t(h3) * s2 + std::uint64_t(h4) * s1;
        std::uint64_t d1 = std::uint64_t(h0) * r1 + std::uint64_t(h1) * r0 + std::uint64_t(h2) * s4 + std::uint64_t(h3) * s3 + std::uint64_t(h4) * s2;
        std::uint64_t d2 = std::uint64_t(h0) * r2 + std::uint64_t(h1) * r1 + std::uint64_t(h2) * r0 + std::uint64_t(h3) * s4 + std::uint64_t(h4) * s3;
        std::uint64_t d3 = std::uint64_t(h0) * r3 + std::uint64_t(h1) * r2 + std::uint64_t(h2) * r1 + std::uint64_t(h3) * r0 + std::uint64_t(h4) * s4;
        std::uint64_t d4 = std::uint64_t(h0) * r4 + std::uint64_t(h1) * r3 + std::uint64_t(h2) * r2 + std::uint64_t(h3) * r1 + std::uint64_t(h4) * r0;

        std::uint32_t c;
        c = static_cast<std::uint32_t>(d0 >> 26); h0 = static_cast<std::uint32_t>(d0) & 0x3ffffffu; d1 += c;
        c = static_cast<std::uint32_t>(d1 >> 26); h1 = static_cast<std::uint32_t>(d1) & 0x3ffffffu; d2 += c;
        c = static_cast<std::uint32_t>(d2 >> 26); h2 = static_cast<std::uint32_t>(d2) & 0x3ffffffu; d3 += c;
        c = static_cast<std::uint32_t>(d3 >> 26); h3 = static_cast<std::uint32_t>(d3) & 0x3ffffffu; d4 += c;
        c = static_cast<std::uint32_t>(d4 >> 26); h4 = static_cast<std::uint32_t>(d4) & 0x3ffffffu; h0 += c * 5;
        c = h0 >> 26; h0 &= 0x3ffffffu; h1 += c;
    }

    std::uint32_t c = h1 >> 26; h1 &= 0x3ffffffu; h2 += c;
    c = h2 >> 26; h2 &= 0x3ffffffu; h3 += c;
    c = h3 >> 26; h3 &= 0x3ffffffu; h4 += c;
    c = h4 >> 26; h4 &= 0x3ffffffu; h0 += c * 5;
    c = h0 >> 26; h0 &= 0x3ffffffu; h1 += c;

    std::uint32_t g0 = h0 + 5; c = g0 >> 26; g0 &= 0x3ffffffu;
    std::uint32_t g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffffu;
    std::uint32_t g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffffu;
    std::uint32_t g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffffu;
    std::uint32_t g4 = h4 + c - (1u << 26);

    std::uint32_t mask = (g4 >> 31) - 1;
    g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask;
    mask = ~mask;
    h0 = (h0 & mask) | g0; h1 = (h1 & mask) | g1; h2 = (h2 & mask) | g2; h3 = (h3 & mask) | g3; h4 = (h4 & mask) | g4;

    h0 = (h0) | (h1 << 26);
    h1 = (h1 >> 6) | (h2 << 20);
    h2 = (h2 >> 12) | (h3 << 14);
    h3 = (h3 >> 18) | (h4 << 8);

    std::uint64_t f = std::uint64_t(h0) + load32LE(key32 + 16); h0 = static_cast<std::uint32_t>(f);
    f = std::uint64_t(h1) + load32LE(key32 + 20) + (f >> 32); h1 = static_cast<std::uint32_t>(f);
    f = std::uint64_t(h2) + load32LE(key32 + 24) + (f >> 32); h2 = static_cast<std::uint32_t>(f);
    f = std::uint64_t(h3) + load32LE(key32 + 28) + (f >> 32); h3 = static_cast<std::uint32_t>(f);

    store32LE(tag + 0, h0);
    store32LE(tag + 4, h1);
    store32LE(tag + 8, h2);
    store32LE(tag + 12, h3);
}

std::array<unsigned char, 32> deriveAeadKey(const std::string& key) {
    RevSha256 sha;
    sha.update("rev-aead-key-v1|");
    sha.update(key);
    return sha.finishBytes();
}

void computeAeadTag(const std::array<unsigned char, 32>& key, const std::array<unsigned char, 12>& nonce,
                    const unsigned char* aad, std::size_t aadLen,
                    const unsigned char* cipher, std::size_t cipherLen,
                    unsigned char tag[16]) {
    std::array<unsigned char, 64> polyKeyBlock{};
    chacha20Block(key, 0, nonce, polyKeyBlock);

    std::vector<unsigned char> macData;
    macData.reserve(aadLen + 16 + cipherLen + 16 + 16);
    if (aadLen > 0) macData.insert(macData.end(), aad, aad + aadLen);
    while (macData.size() % 16 != 0) macData.push_back(0);
    if (cipherLen > 0) macData.insert(macData.end(), cipher, cipher + cipherLen);
    while (macData.size() % 16 != 0) macData.push_back(0);
    unsigned char lens[16]{};
    store64LE(lens, static_cast<std::uint64_t>(aadLen));
    store64LE(lens + 8, static_cast<std::uint64_t>(cipherLen));
    macData.insert(macData.end(), lens, lens + 16);

    poly1305Mac(polyKeyBlock.data(), macData.data(), macData.size(), tag);
}

bool fillCsprng(unsigned char* out, std::size_t len) {
    if (len == 0) return true;
#ifdef _WIN32
    return BCryptGenRandom(nullptr, out, static_cast<ULONG>(len), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    arc4random_buf(out, len);
    return true;
#elif defined(__linux__) && (!defined(__ANDROID__) || (defined(__ANDROID_API__) && __ANDROID_API__ >= 28))
    std::size_t offset = 0;
    while (offset < len) {
        ssize_t n = ::getrandom(out + offset, len - offset, 0);
        if (n > 0) {
            offset += static_cast<std::size_t>(n);
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        break;
    }
    if (offset == len) return true;
    std::ifstream urandom("/dev/urandom", std::ios::binary);
    if (!urandom) return false;
    urandom.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(len));
    return urandom.good() && static_cast<std::size_t>(urandom.gcount()) == len;
#else
    std::ifstream urandom("/dev/urandom", std::ios::binary);
    if (!urandom) return false;
    urandom.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(len));
    return urandom.good() && static_cast<std::size_t>(urandom.gcount()) == len;
#endif
}

} // namespace

std::string revEncryptPayload(const std::string& plaintext, const std::string& key) {
    if (key.empty()) return plaintext;
    const auto aeadKey = deriveAeadKey(key);
    std::array<unsigned char, 12> nonce{};
    if (!fillCsprng(nonce.data(), nonce.size())) {
        return "enc:error:csprng_unavailable";
    }

    std::vector<unsigned char> cipher(plaintext.size());
    chacha20Xor(aeadKey, 1, nonce, reinterpret_cast<const unsigned char*>(plaintext.data()), cipher.data(), plaintext.size());

    static constexpr unsigned char kAad[] = {'r', 'e', 'v', '-', 'a', 'e', 'a', 'd', '-', 'v', '1'};
    unsigned char tag[16]{};
    computeAeadTag(aeadKey, nonce, kAad, sizeof(kAad), cipher.data(), cipher.size(), tag);

    return "enc:" + toHex(nonce.data(), nonce.size()) + ":" + toHex(cipher.data(), cipher.size()) + ":" + toHex(tag, 16);
}

bool revDecryptPayload(const std::string& encoded, const std::string& key, std::string& outPlaintext) {
    if (encoded.rfind("enc:", 0) != 0) {
        outPlaintext = encoded;
        return true;
    }
    if (key.empty()) return false;
    auto p1 = encoded.find(':', 4);
    if (p1 == std::string::npos) return false;
    auto p2 = encoded.find(':', p1 + 1);
    if (p2 == std::string::npos) return false;
    const std::string nonceHex = encoded.substr(4, p1 - 4);
    const std::string cipherHex = encoded.substr(p1 + 1, p2 - p1 - 1);
    const std::string tagHex = encoded.substr(p2 + 1);

    std::vector<unsigned char> nonceVec, cipher;
    if (!fromHex(nonceHex, nonceVec) || nonceVec.size() != 12) return false;
    if (!fromHex(cipherHex, cipher)) return false;

    std::array<unsigned char, 12> nonce{};
    std::memcpy(nonce.data(), nonceVec.data(), 12);
    const auto aeadKey = deriveAeadKey(key);

    static constexpr unsigned char kAad[] = {'r', 'e', 'v', '-', 'a', 'e', 'a', 'd', '-', 'v', '1'};
    unsigned char expectedTag[16]{};
    computeAeadTag(aeadKey, nonce, kAad, sizeof(kAad), cipher.data(), cipher.size(), expectedTag);
    if (!constantTimeEquals(tagHex, toHex(expectedTag, 16))) return false;

    outPlaintext.resize(cipher.size());
    chacha20Xor(aeadKey, 1, nonce, cipher.data(), reinterpret_cast<unsigned char*>(&outPlaintext[0]), cipher.size());
    return true;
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

std::string revRedactStructured(const std::string& input) {
    // Handles nested JSON objects/arrays (`"key":"val"` or `"key":{...}`) and `key=val` pairs.
    std::string out;
    out.reserve(input.size());
    std::size_t i = 0;
    const std::size_t n = input.size();
    while (i < n) {
        if (input[i] == '"') {
            std::size_t endKey = i + 1;
            while (endKey < n && input[endKey] != '"') {
                if (input[endKey] == '\\' && endKey + 1 < n) endKey += 2;
                else ++endKey;
            }
            if (endKey < n) {
                std::string key = input.substr(i + 1, endKey - i - 1);
                std::size_t j = endKey + 1;
                while (j < n && (input[j] == ' ' || input[j] == '\t')) ++j;
                if (j < n && input[j] == ':' && revIsSensitiveKey(key)) {
                    out.append(input, i, (j + 1) - i);
                    ++j;
                    while (j < n && (input[j] == ' ' || input[j] == '\t')) {
                        out.push_back(input[j]);
                        ++j;
                    }
                    if (j < n && input[j] == '"') {
                        std::size_t endVal = j + 1;
                        while (endVal < n && input[endVal] != '"') {
                            if (input[endVal] == '\\' && endVal + 1 < n) endVal += 2;
                            else ++endVal;
                        }
                        if (endVal < n) {
                            std::string secretVal = input.substr(j + 1, endVal - j - 1);
                            out.append("\"[REDACTED:sha256:");
                            out.append(revSha256Hex(secretVal).substr(0, 12));
                            out.append("]\"");
                            i = endVal + 1;
                            continue;
                        }
                    } else if (j < n && (input[j] == '{' || input[j] == '[')) {
                        char openC = input[j], closeC = (openC == '{' ? '}' : ']');
                        int depth = 0;
                        std::size_t endVal = j;
                        bool inStr = false;
                        while (endVal < n) {
                            char c = input[endVal];
                            if (c == '"' && (endVal == j || input[endVal - 1] != '\\')) inStr = !inStr;
                            else if (!inStr) {
                                if (c == openC) ++depth;
                                else if (c == closeC) { --depth; if (depth == 0) { ++endVal; break; } }
                            }
                            ++endVal;
                        }
                        std::string secretVal = input.substr(j, endVal - j);
                        out.append("\"[REDACTED:sha256:");
                        out.append(revSha256Hex(secretVal).substr(0, 12));
                        out.append("]\"");
                        i = endVal;
                        continue;
                    } else {
                        std::size_t endVal = j;
                        while (endVal < n && input[endVal] != ',' && input[endVal] != '}' && input[endVal] != ']') ++endVal;
                        std::string secretVal = input.substr(j, endVal - j);
                        out.append("\"[REDACTED:sha256:");
                        out.append(revSha256Hex(secretVal).substr(0, 12));
                        out.append("]\"");
                        i = endVal;
                        continue;
                    }
                }
            }
        }
        // Check `key=value` tokens
        if (std::isalpha(static_cast<unsigned char>(input[i])) || input[i] == '_') {
            std::size_t startK = i;
            std::size_t k = i;
            while (k < n && (std::isalnum(static_cast<unsigned char>(input[k])) || input[k] == '_')) ++k;
            if (k < n && input[k] == '=') {
                std::string key = input.substr(startK, k - startK);
                if (revIsSensitiveKey(key)) {
                    std::size_t vEnd = k + 1;
                    while (vEnd < n && !std::isspace(static_cast<unsigned char>(input[vEnd])) &&
                           input[vEnd] != ',' && input[vEnd] != '&' && input[vEnd] != ';' &&
                           input[vEnd] != '}' && input[vEnd] != ')') {
                        ++vEnd;
                    }
                    std::string val = input.substr(k + 1, vEnd - (k + 1));
                    out.append(key);
                    out.push_back('=');
                    out.append("[REDACTED:sha256:");
                    out.append(revSha256Hex(val).substr(0, 12));
                    out.push_back(']');
                    i = vEnd;
                    continue;
                }
            }
        }
        out.push_back(input[i]);
        ++i;
    }
    return out;
}

std::string revRedactText(const std::string& input) {
    std::string structured = revRedactStructured(input);
    if (structured != input) return structured;
    if (revIsSensitiveKey(input)) {
        return "[REDACTED:sha256:" + revSha256Hex(input).substr(0, 12) + "]";
    }
    return input;
}

std::string revSanitizeDiagnostic(const std::string& msg) {
    return revRedactStructured(msg);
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
    std::string acc = journalBaseSeed(*this);
    for (const auto& ev : events) {
        acc = computeEventChainHash(acc, ev);
    }
    return acc;
}

bool RevJournal::verifyIntegrity(std::string& error) const {
    if (deleted) {
        error = "REV integrity error: trace has been deleted";
        return false;
    }
    std::string acc = journalBaseSeed(*this);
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
        error = "REV integrity error: root hash mismatch";
        return false;
    }
    return true;
}

bool RevJournal::authorizeAccess(const RevAccessContext& ctx, const std::string& action, std::int64_t nowMs, std::string& error) const {
    if (deleted) {
        error = "REV access denied: trace '" + traceId + "' has been deleted";
        return false;
    }
    if (retentionUntilMs > 0 && nowMs > retentionUntilMs) {
        error = "REV access denied: trace '" + traceId + "' exceeded retention TTL";
        return false;
    }
    if (tenantId != ctx.tenantId) {
        error = "REV tenant isolation violation: principal tenant '" + ctx.tenantId +
                "' cannot access trace owned by tenant '" + tenantId + "'";
        return false;
    }
    if (action == "replay" && !ctx.authorizedForReplay) {
        error = "REV authorization denied: principal '" + ctx.principalId + "' lacks replay permission";
        return false;
    }
    if (action == "decrypt" && !ctx.authorizedForDecrypt) {
        error = "REV authorization denied: principal '" + ctx.principalId + "' lacks decrypt permission";
        return false;
    }
    if (action == "delete" && !ctx.authorizedForDelete) {
        error = "REV authorization denied: principal '" + ctx.principalId + "' lacks delete permission";
        return false;
    }
    return true;
}

bool RevJournal::applyRetention(std::int64_t nowMs) {
    if (retentionUntilMs > 0 && nowMs > retentionUntilMs) {
        for (auto& ev : events) {
            ev.inputPayload = "[EXPIRED]";
            ev.resultPayload = "[EXPIRED]";
        }
        deleted = true;
        return true;
    }
    return false;
}

bool RevJournal::tombstoneDelete(const RevAccessContext& ctx, std::string& error) {
    if (!authorizeAccess(ctx, "delete", 0, error)) return false;
    for (auto& ev : events) {
        ev.inputPayload = "[DELETED]";
        ev.resultPayload = "[DELETED]";
    }
    deleted = true;
    return true;
}

bool RevJournal::migrateFromLegacy(const std::string& targetCompilerHash, const std::string& targetRuntimeHash, std::string& error) {
    if (deleted) {
        error = "cannot migrate deleted trace";
        return false;
    }
    if (formatVersion == "0.1.4" || formatVersion == "0.1.5") {
        formatVersion = "1";
    }
    compilerHash = targetCompilerHash;
    runtimeHash = targetRuntimeHash;
    std::string acc = journalBaseSeed(*this);
    for (auto& ev : events) {
        if (ev.effectId == "Std.Clock.now") ev.effectId = "Clock.clockMillis";
        else if (ev.effectId == "Std.Random.next") ev.effectId = "Random.randInt";
        ev.compilerHash = targetCompilerHash;
        ev.runtimeHash = targetRuntimeHash;
        ev.eventHash = computeEventChainHash(acc, ev);
        acc = ev.eventHash;
    }
    rootHash = acc;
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
    writeStr(out, tenantId);
    writeU64(out, static_cast<std::uint64_t>(retentionUntilMs));
    writeU32(out, (deleted ? 1u : 0u) | (encrypted ? 2u : 0u));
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
    std::uint64_t retU64 = 0;
    std::uint32_t flags = 0;
    if (!readStr(in, formatVersion) ||
        !readStr(in, traceId) ||
        !readStr(in, executionId) ||
        !readStr(in, parentTraceId) ||
        !readU64(in, forkedAtSequence) ||
        !readStr(in, tenantId) ||
        !readU64(in, retU64) ||
        !readU32(in, flags) ||
        !readStr(in, compilerHash) ||
        !readStr(in, runtimeHash) ||
        !readStr(in, packageHash) ||
        !readStr(in, rootHash) ||
        !readU64(in, count)) {
        error = "corrupted .nqrev metadata";
        return false;
    }
    retentionUntilMs = static_cast<std::int64_t>(retU64);
    deleted = (flags & 1u) != 0;
    encrypted = (flags & 2u) != 0;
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
    if (in.peek() != std::char_traits<char>::eof()) {
        error = "trailing bytes after .nqrev events";
        return false;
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
        << "  \"tenant_id\": \"" << jsonEscape(tenantId) << "\",\n"
        << "  \"encrypted\": " << (encrypted ? "true" : "false") << ",\n"
        << "  \"deleted\": " << (deleted ? "true" : "false") << ",\n"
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
    forked.tenantId = tenantId;
    forked.encrypted = encrypted;
    forked.traceId = newTraceId.empty()
        ? ("fork-" + revSha256Hex(traceId + ":" + std::to_string(sequence)).substr(0, 16))
        : newTraceId;
    forked.executionId = "exec-" + forked.traceId;
    forked.compilerHash = compilerHash;
    forked.runtimeHash = runtimeHash;
    forked.packageHash = packageHash;

    std::string acc = journalBaseSeed(forked);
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
    const std::size_t n = (std::min)(expected.events.size(), actual.events.size());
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
    const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto nowNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    journal_.traceId = "trace-" + revSha256Hex("noqeri-rev-" + std::to_string(nowNs)).substr(0, 16);
    journal_.executionId = "exec-" + journal_.traceId;
    journal_.createdAtMs = nowMs;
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
    const std::string inputHash = privacySalt_.empty()
        ? revSha256Hex(rawInput)
        : revHmacSha256Hex(privacySalt_, rawInput);
    const std::string inputSchema = revInferSchema(args);

    if (mode_ == RevMode::Replay || mode_ == RevMode::Verify) {
        const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        if (!journal_.authorizeAccess(accessCtx_, "replay", nowMs, error)) {
            return std::nullopt;
        }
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
                revSanitizeDiagnostic("REV replay divergence: trace exhausted at sequence " +
                    std::to_string(replayCursor_ + 1) + " while executing '" + effectId +
                    "' (silent live fallback forbidden)")
            };
            error = lastDivergence_.reason;
            return std::nullopt;
        }
        const RevEvent& expected = journal_.events[replayCursor_];
        if (expected.policyDecision == RevPolicyDecision::Deny) {
            error = "REV policy denied effect '" + expected.effectId + "' at sequence " + std::to_string(expected.sequence);
            return std::nullopt;
        }
        if (expected.effectId != effectId || expected.inputHash != inputHash) {
            lastDivergence_ = RevDivergence{
                true,
                expected.sequence,
                expected.parentEventId,
                expected.effectId,
                effectId,
                expected.inputHash,
                inputHash,
                revSanitizeDiagnostic("REV replay divergence at sequence " + std::to_string(expected.sequence) +
                    " (parent=" + std::to_string(expected.parentEventId) + "): expected effect '" +
                    expected.effectId + "' (" + expected.inputHash.substr(0, 8) + "), got '" +
                    effectId + "' (" + inputHash.substr(0, 8) + ")")
            };
            error = lastDivergence_.reason;
            return std::nullopt;
        }
        if (!expected.failureState.empty()) {
            ++replayCursor_;
            error = revSanitizeDiagnostic(expected.failureState);
            return std::nullopt;
        }
        std::string payload = expected.resultPayload;
        if (payload.rfind("enc:", 0) == 0) {
            if (!accessCtx_.authorizedForDecrypt) {
                error = "REV decryption denied: principal lacks decrypt authorization";
                return std::nullopt;
            }
            std::string decrypted;
            if (!revDecryptPayload(payload, encryptionKey_, decrypted)) {
                error = "REV decryption failed: invalid key or MAC";
                return std::nullopt;
            }
            payload = std::move(decrypted);
        }
        if (!expected.resultHash.empty() && expected.resultPayload != "<redacted>") {
            const std::string computedResultHash = privacySalt_.empty()
                ? revSha256Hex(payload)
                : revHmacSha256Hex(privacySalt_, payload);
            if (computedResultHash != expected.resultHash) {
                error = "REV replay integrity error: result hash mismatch at sequence " + std::to_string(expected.sequence);
                return std::nullopt;
            }
        }
        auto val = revDeserializeNirValue(payload);
        if (!val.has_value()) {
            error = "REV replay error: invalid recorded result payload at sequence " + std::to_string(expected.sequence);
            return std::nullopt;
        }
        ++replayCursor_;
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
    if (!encryptionKey_.empty() && sensitive) {
        ev.inputPayload = revEncryptPayload(rawInput, encryptionKey_);
    } else {
        ev.inputPayload = sensitive ? revRedactText(rawInput) : rawInput;
    }
    ev.policyDecision = sensitive ? RevPolicyDecision::Redact : RevPolicyDecision::Allow;
    ev.status = RevEventStatus::Committed;
    ev.schedulerDecision = "seq";
    ev.clockMs = static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());

    if (res.has_value()) {
        const std::string ser = revSerializeNirValue(*res);
        ev.resultSchema = revInferSchema({*res});
        if (!encryptionKey_.empty() && sensitive) {
            ev.resultPayload = revEncryptPayload(ser, encryptionKey_);
        } else {
            ev.resultPayload = sensitive ? revRedactText(ser) : ser;
        }
        ev.resultHash = privacySalt_.empty() ? revSha256Hex(ser) : revHmacSha256Hex(privacySalt_, ser);
    } else {
        ev.failureState = revSanitizeDiagnostic(liveErr);
        ev.resultSchema = "error";
        ev.resultHash = revSha256Hex(ev.failureState);
    }

    const std::string prevHash = journal_.events.empty()
        ? journalBaseSeed(journal_)
        : journal_.events.back().eventHash;
    ev.eventHash = computeEventChainHash(prevHash, ev);
    journal_.events.push_back(std::move(ev));
    journal_.rootHash = journal_.events.back().eventHash;

    if (!res.has_value()) {
        error = revSanitizeDiagnostic(liveErr);
    }
    return res;
}

std::optional<NirValue> RevSession::interceptOpaqueNative(
    const std::string& symbolName,
    const std::vector<NirValue>& args,
    const std::function<std::optional<NirValue>(std::string&)>& nativeFn,
    std::string& error) {
    return interceptEffect("OpaqueNative." + symbolName, "c_abi:" + symbolName, args, nativeFn, error);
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
    ev.inputHash = privacySalt_.empty() ? revSha256Hex(serIn) : revHmacSha256Hex(privacySalt_, serIn);
    bool redact = (policy == "redact") || revIsSensitiveKey(inputPayload) || revIsSensitiveKey(effectId);
    if (!encryptionKey_.empty() && redact) {
        ev.inputPayload = revEncryptPayload(serIn, encryptionKey_);
        ev.resultPayload = revEncryptPayload(serRes, encryptionKey_);
    } else {
        ev.inputPayload = redact ? revRedactText(serIn) : serIn;
        ev.resultPayload = redact ? revRedactText(serRes) : serRes;
    }
    ev.resultSchema = "(string)";
    ev.resultHash = privacySalt_.empty() ? revSha256Hex(serRes) : revHmacSha256Hex(privacySalt_, serRes);
    ev.policyDecision = redact ? RevPolicyDecision::Redact : RevPolicyDecision::Allow;
    ev.status = (mode_ == RevMode::Replay || mode_ == RevMode::Verify)
        ? RevEventStatus::Replayed
        : (mode_ == RevMode::Simulate ? RevEventStatus::Simulated : RevEventStatus::Committed);
    ev.schedulerDecision = "seq";
    ev.clockMs = static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());

    const std::string prevHash = journal_.events.empty()
        ? journalBaseSeed(journal_)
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
        << "  \"tenant_id\": \"" << jsonEscape(journal_.tenantId) << "\",\n"
        << "  \"root_hash\": \"" << jsonEscape(journal_.rootHash) << "\",\n"
        << "  \"events_total\": " << journal_.events.size() << ",\n"
        << "  \"events_replayed\": " << replayCursor_ << ",\n"
        << "  \"matched\": " << (matched ? "true" : "false") << ",\n"
        << "  \"details\": \"" << jsonEscape(revSanitizeDiagnostic(details)) << "\"\n"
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

extern "C" int32_t noqeri_rev_opaque_boundary(
    const char* symbol_name,
    const char* input_payload,
    char* out_buf,
    size_t out_cap,
    int32_t (*native_fn)(const char* input, char* out_buf, size_t out_cap, void* ctx),
    void* ctx) {
    if (!symbol_name || !out_buf || out_cap == 0) return -1;
    auto* session = noe::activeRevSession();
    const std::string sym(symbol_name);
    const std::string inStr(input_payload ? input_payload : "");
    if (!session || session->mode() == noe::RevMode::Live) {
        if (!native_fn) return -2;
        return native_fn(inStr.c_str(), out_buf, out_cap, ctx);
    }
    std::string err;
    auto res = session->interceptOpaqueNative(sym, {noe::NirValue(inStr)}, [&](std::string& liveErr) -> std::optional<noe::NirValue> {
        if (!native_fn) {
            liveErr = "missing native callback for opaque effect " + sym;
            return std::nullopt;
        }
        int32_t rc = native_fn(inStr.c_str(), out_buf, out_cap, ctx);
        if (rc != 0) {
            liveErr = "opaque native effect '" + sym + "' failed with status " + std::to_string(rc);
            return std::nullopt;
        }
        return noe::NirValue(std::string(out_buf));
    }, err);
    if (!res.has_value()) return -3;
    if (auto* s = std::get_if<std::string>(&*res)) {
        const std::size_t n = std::min<std::size_t>(s->size(), out_cap - 1);
        std::memcpy(out_buf, s->data(), n);
        out_buf[n] = '\0';
    }
    return 0;
}
