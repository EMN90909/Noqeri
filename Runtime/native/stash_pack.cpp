// SPDX-License-Identifier: MIT OR Apache-2.0
// Deterministic Noqeri Stash (STASH) packaging. This file deliberately uses
// only C++17 and the standard library so `noqeri pkg pack` works offline and
// does not require Node.js, npm, or an external archive utility.
#include "stash_pack.hpp"
#include "../../Include/noqeri/stash_archive.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#if defined(NOQERI_REGISTRY_NETWORK)
#include <curl/curl.h>
#endif

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kMaxFiles = 256;
constexpr std::size_t kMaxSourceBytes = 20 * 1024 * 1024;
constexpr std::size_t kMaxArchiveBytes = 20 * 1024 * 1024;

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

std::string readFile(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) fail("cannot read " + path.string());
    return {std::istreambuf_iterator<char>(stream), {}};
}

void writeFile(const fs::path& path, std::string_view bytes) {
    if (!path.parent_path().empty()) fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) fail("cannot write " + path.string());
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!stream) fail("write failed " + path.string());
}

bool safePath(const std::string& path) {
    if (path.empty() || path.front() == '/' || path.find('\\') != std::string::npos ||
        path.find('\0') != std::string::npos || fs::path(path).is_absolute() ||
        fs::path(path).has_root_name()) return false;
    for (const auto& component : fs::path(path)) {
        if (component.empty() || component == "." || component == "..") return false;
    }
    return true;
}

struct FileEntry { std::string name; std::string bytes; };

noqeri::stash::PackageInfo readManifest(const fs::path& root) {
    const auto path = root / "project.nqon";
    const auto source = readFile(path);
    std::smatch match;
    const std::regex name(R"re(\bname\s*[:=]\s*"([a-z0-9][a-z0-9-]*/[a-z0-9][a-z0-9-]*)")re");
    const std::regex version(R"re(\bversion\s*[:=]\s*"((?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)(?:-[0-9A-Za-z.-]+)?(?:\+[0-9A-Za-z.-]+)?)")re");
    const std::regex entry(R"re(\bentry\s*[:=]\s*"([^"\\]+\.noqeri)")re");
    if (!std::regex_search(source, match, name)) fail("project.nqon has no valid name");
    noqeri::stash::PackageInfo info;
    info.coordinate = match[1].str();
    if (!std::regex_search(source, match, version)) fail("project.nqon has no valid version");
    info.version = match[1].str();
    if (!std::regex_search(source, match, entry)) fail("project.nqon has no valid entry");
    info.entry = match[1].str();
    if (!safePath(info.entry)) fail("package entry is unsafe");
    info.manifest = source;
    return info;
}

void collectFiles(const fs::path& root, const fs::path& directory,
                  std::vector<FileEntry>& files, std::size_t& bytes) {
    if (files.size() > kMaxFiles) fail("package contains too many files");
    std::error_code error;
    fs::directory_iterator iterator(directory, fs::directory_options::skip_permission_denied, error);
    if (error) fail("cannot inspect package directory: " + error.message());
    for (const auto& item : iterator) {
        const auto name = item.path().filename().string();
        if (item.is_directory(error)) {
            if (name == ".git" || name == ".noqeri" || name == "build" || name == "dist" || name == "target") continue;
            collectFiles(root, item.path(), files, bytes);
            continue;
        }
        if (error) fail("cannot inspect package entry: " + error.message());
        if (!item.is_regular_file(error)) {
            if (item.is_symlink(error)) fail("symlinks are not allowed in a stash: " + item.path().string());
            continue;
        }
        const auto relative = fs::relative(item.path(), root, error).generic_string();
        if (error || !safePath(relative)) fail("unsafe package path: " + relative);
        if (relative == ".noqeri-integrity.json") continue;
        auto data = readFile(item.path());
        bytes += data.size();
        if (bytes > kMaxSourceBytes) fail("package source exceeds 9 MiB");
        files.push_back({relative, std::move(data)});
        if (files.size() > kMaxFiles) fail("package contains too many files");
    }
}

void putOctal(std::array<unsigned char, 512>& header, std::size_t offset,
              std::size_t width, std::uint64_t value) {
    std::ostringstream text;
    text << std::oct << std::setw(static_cast<int>(width - 1)) << std::setfill('0') << value;
    const auto encoded = text.str();
    std::copy(encoded.begin(), encoded.end(), header.begin() + static_cast<std::ptrdiff_t>(offset));
    header[offset + width - 1] = 0;
}

std::array<unsigned char, 512> tarHeader(const FileEntry& file) {
    if (file.name.size() > 100) fail("package path exceeds tar header limit: " + file.name);
    std::array<unsigned char, 512> header{};
    std::copy(file.name.begin(), file.name.end(), header.begin());
    putOctal(header, 100, 8, 0644);
    putOctal(header, 108, 8, 0);
    putOctal(header, 116, 8, 0);
    putOctal(header, 124, 12, file.bytes.size());
    putOctal(header, 136, 12, 0);
    std::fill(header.begin() + 148, header.begin() + 156, ' ');
    header[156] = '0';
    const std::array<unsigned char, 6> magic{'u','s','t','a','r',0};
    std::copy(magic.begin(), magic.end(), header.begin() + 257);
    header[263] = '0'; header[264] = '0';
    const std::uint32_t checksum = std::accumulate(header.begin(), header.end(), 0u);
    putOctal(header, 148, 8, checksum);
    return header;
}

std::string tar(const std::vector<FileEntry>& files) {
    std::string output;
    for (const auto& file : files) {
        const auto header = tarHeader(file);
        output.append(reinterpret_cast<const char*>(header.data()), header.size());
        output += file.bytes;
        output.append((512 - (file.bytes.size() % 512)) % 512, '\0');
    }
    output.append(1024, '\0');
    return output;
}

std::uint32_t crc32(std::string_view bytes) {
    std::uint32_t crc = 0xffffffffu;
    for (const unsigned char byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            const std::uint32_t mask = 0u - (crc & 1u);
            crc = (crc >> 1) ^ (0xedb88320u & mask);
        }
    }
    return ~crc;
}

void appendLe32(std::string& output, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) output.push_back(static_cast<char>((value >> shift) & 0xff));
}

// A valid deterministic gzip stream using DEFLATE stored blocks. It trades a
// little compression ratio for a tiny, dependency-free and reproducible packer.
std::string gzipStored(std::string_view input) {
    std::string output("\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\x03", 10);
    if (input.empty()) output += "\x01\x00\x00\xff\xff";
    std::size_t offset = 0;
    while (offset < input.size()) {
        const auto count = std::min<std::size_t>(65535, input.size() - offset);
        const bool final = offset + count == input.size();
        output.push_back(static_cast<char>(final ? 1 : 0));
        const auto length = static_cast<std::uint16_t>(count);
        const auto inverse = static_cast<std::uint16_t>(~length);
        output.push_back(static_cast<char>(length & 0xff)); output.push_back(static_cast<char>(length >> 8));
        output.push_back(static_cast<char>(inverse & 0xff)); output.push_back(static_cast<char>(inverse >> 8));
        output.append(input.substr(offset, count)); offset += count;
    }
    appendLe32(output, crc32(input));
    appendLe32(output, static_cast<std::uint32_t>(input.size()));
    return output;
}

class Sha256 {
public:
    void update(std::string_view text) { for (const unsigned char byte : text) updateByte(byte); }
    std::string finish() {
        const auto original = bitLength_;
        updateByte(0x80);
        while (bufferSize_ != 56) updateByte(0);
        for (int shift = 56; shift >= 0; shift -= 8) updateByte(static_cast<unsigned char>(original >> shift));
        std::ostringstream result; result << std::hex << std::setfill('0');
        for (const auto word : state_) result << std::setw(8) << word;
        return result.str();
    }
private:
    static std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void updateByte(unsigned char byte) {
        buffer_[bufferSize_++] = byte; bitLength_ += 8;
        if (bufferSize_ == 64) { transform(); bufferSize_ = 0; }
    }
    void transform() {
        static constexpr std::array<std::uint32_t, 64> k = {
            0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
            0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
            0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
            0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
            0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
            0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
            0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
            0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
        std::array<std::uint32_t, 64> w{};
        for (std::size_t i = 0; i < 16; ++i) w[i] = (static_cast<std::uint32_t>(buffer_[i*4]) << 24) |
            (static_cast<std::uint32_t>(buffer_[i*4+1]) << 16) | (static_cast<std::uint32_t>(buffer_[i*4+2]) << 8) | buffer_[i*4+3];
        for (std::size_t i = 16; i < 64; ++i) { auto s0=rotr(w[i-15],7)^rotr(w[i-15],18)^(w[i-15]>>3); auto s1=rotr(w[i-2],17)^rotr(w[i-2],19)^(w[i-2]>>10); w[i]=w[i-16]+s0+w[i-7]+s1; }
        auto a=state_[0],b=state_[1],c=state_[2],d=state_[3],e=state_[4],f=state_[5],g=state_[6],h=state_[7];
        for (std::size_t i=0;i<64;++i) { auto s1=rotr(e,6)^rotr(e,11)^rotr(e,25); auto ch=(e&f)^((~e)&g); auto t1=h+s1+ch+k[i]+w[i]; auto s0=rotr(a,2)^rotr(a,13)^rotr(a,22); auto maj=(a&b)^(a&c)^(b&c); auto t2=s0+maj; h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2; }
        state_[0]+=a;state_[1]+=b;state_[2]+=c;state_[3]+=d;state_[4]+=e;state_[5]+=f;state_[6]+=g;state_[7]+=h;
    }
    std::array<std::uint32_t,8> state_{0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    std::array<unsigned char,64> buffer_{}; std::size_t bufferSize_=0; std::uint64_t bitLength_=0;
};

std::string sha256(std::string_view value) { Sha256 hash; hash.update(value); return hash.finish(); }

#if defined(NOQERI_REGISTRY_NETWORK)
size_t receive(char* data, size_t size, size_t count, void* target) {
    auto* output = static_cast<std::string*>(target); const auto length = size * count;
    output->append(data, length); return length;
}

std::string base64(std::string_view input) {
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string output; output.reserve((input.size()+2)/3*4);
    for (std::size_t i=0;i<input.size();i+=3) { const auto a=static_cast<unsigned char>(input[i]); const auto b=i+1<input.size()?static_cast<unsigned char>(input[i+1]):0; const auto c=i+2<input.size()?static_cast<unsigned char>(input[i+2]):0; output += alphabet[a>>2]; output += alphabet[((a&3)<<4)|(b>>4)]; output += i+1<input.size()?alphabet[((b&15)<<2)|(c>>6)]:'='; output += i+2<input.size()?alphabet[c&63]:'='; }
    return output;
}
std::string jsonEscape(const std::string& value) {
    std::string out = "\"";
    for (const char c : value) {
        if (c == '\\' || c == '\"') out.push_back('\\');
        if (c == '\n') { out += "\\n"; continue; }
        if (c == '\r') { out += "\\r"; continue; }
        out.push_back(c);
    }
    out.push_back('\"');
    return out;
}

int publishJson(const std::string& url, const std::string& token, const noqeri::stash::PackageInfo& info,
                const std::string& archive) {
    CURL* curl = curl_easy_init(); if (!curl) fail("libcurl initialization failed");
    const auto body = std::string("{\"namespace\":") + jsonEscape(info.coordinate.substr(0, info.coordinate.find('/'))) +
        ",\"name\":" + jsonEscape(info.coordinate.substr(info.coordinate.find('/') + 1)) +
        ",\"version\":" + jsonEscape(info.version) + ",\"license\":\"MIT OR Apache-2.0\",\"description\":" + jsonEscape("Noqeri package " + info.coordinate) + ",\"entry\":" + jsonEscape(info.entry) +
        ",\"archive_sha256\":" + jsonEscape(sha256(archive)) + ",\"archive_base64\":" + jsonEscape(base64(archive)) + "}";
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, ("Authorization: Bearer " + token).c_str());
    std::string response; curl_easy_setopt(curl, CURLOPT_URL, (url + "/v1/publish").c_str()); curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers); curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str()); curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive); curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response); curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L); curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L); curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L); curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    const auto result = curl_easy_perform(curl); long status = 0; curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status); curl_slist_free_all(headers); curl_easy_cleanup(curl);
    if (result != CURLE_OK || status < 200 || status >= 300) fail("private registry publish failed (HTTP " + std::to_string(status) + "): " + response);
    return 0;
}
#endif

} // namespace

namespace noqeri::stash {

PackageInfo pack(const fs::path& requestedRoot, const fs::path& requestedOutput) {
    const auto root = fs::absolute(requestedRoot);
    if (!fs::is_directory(root)) fail("package root is not a directory: " + root.string());
    auto info = readManifest(root);
    std::vector<FileEntry> files; std::size_t sourceBytes = 0; collectFiles(root, root, files, sourceBytes);
    if (std::none_of(files.begin(), files.end(), [](const FileEntry& f){ return f.name == "project.nqon"; })) fail("project.nqon is missing");
    if (std::none_of(files.begin(), files.end(), [&](const FileEntry& f){ return f.name == info.entry; })) fail("package entry is missing: " + info.entry);
    std::sort(files.begin(), files.end(), [](const FileEntry& a, const FileEntry& b){ return a.name < b.name; });
    const auto archive = gzipStored(tar(files));
    if (archive.size() > kMaxArchiveBytes) fail("stash archive exceeds 20 MiB");
    auto output = requestedOutput;
    if (output.empty()) output = fs::path("target") / (info.coordinate.substr(info.coordinate.find('/')+1) + "-" + info.version + ".stash");
    writeFile(output, archive);
    std::cout << "packed " << info.coordinate << "@" << info.version << " -> " << output.string() << "\n"
              << "archive-sha256: sha256:" << sha256(archive) << "\n";
    return info;
}

int publish(const fs::path& root, const fs::path& output, const std::string& registry_url, const std::string& token) {
    const auto info = pack(root, output); const auto archive = readFile(output.empty() ? fs::path("target") / (info.coordinate.substr(info.coordinate.find('/')+1) + "-" + info.version + ".stash") : output);
#if defined(NOQERI_REGISTRY_NETWORK)
    if (registry_url.empty() || token.empty()) fail("publish requires NOQERI_REGISTRY_API_URL (or NOQERI_PRIVATE_REGISTRY_URL) and NOQERI_REGISTRY_TOKEN");
    publishJson(registry_url, token, info, archive);
    std::cout << "published " << info.coordinate << "@" << info.version << "\n"; return 0;
#else
    (void)registry_url; (void)token; (void)archive; fail("native HTTPS unavailable: rebuild Noqeri SDK with libcurl");
#endif
}

} // namespace noqeri::stash

namespace noqeri_stash {

namespace {

constexpr std::size_t kStashHeaderSize = 72;
constexpr std::size_t kStashEntrySize = 56;
constexpr std::size_t kStashMaxManifest = 16u * 1024u * 1024u;
constexpr std::size_t kStashMaxPayload = 256u * 1024u * 1024u;
constexpr std::uint32_t kStashMaxEntries = 65536u;

std::uint32_t adler32Update(std::uint32_t state, std::string_view data) {
    std::uint32_t a = state & 0xFFFFu;
    std::uint32_t b = (state >> 16) & 0xFFFFu;
    for (const unsigned char ch : data) {
        a = (a + ch) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

std::uint32_t adler32(std::string_view data) {
    return adler32Update(1u, data);
}

void writeU16Le(std::string& out, std::uint16_t v) {
    out.push_back(static_cast<char>(v & 0xFFu));
    out.push_back(static_cast<char>((v >> 8) & 0xFFu));
}

void writeU32Le(std::string& out, std::uint32_t v) {
    out.push_back(static_cast<char>(v & 0xFFu));
    out.push_back(static_cast<char>((v >> 8) & 0xFFu));
    out.push_back(static_cast<char>((v >> 16) & 0xFFu));
    out.push_back(static_cast<char>((v >> 24) & 0xFFu));
}

std::uint16_t readU16Le(std::string_view s, std::size_t off) {
    return static_cast<std::uint16_t>(
        static_cast<unsigned char>(s[off]) |
        (static_cast<unsigned int>(static_cast<unsigned char>(s[off + 1])) << 8));
}

std::uint32_t readU32Le(std::string_view s, std::size_t off) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(s[off])) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(s[off + 1])) << 8) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(s[off + 2])) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(s[off + 3])) << 24);
}

int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

std::string hexToRaw32(std::string_view hex) {
    std::string raw(32, '\0');
    if (hex.size() != 64) return raw;
    for (std::size_t i = 0; i < 32; ++i) {
        const int hi = hexNibble(hex[i * 2]);
        const int lo = hexNibble(hex[i * 2 + 1]);
        raw[i] = static_cast<char>(((hi < 0 ? 0 : hi) << 4) | (lo < 0 ? 0 : lo));
    }
    return raw;
}

std::string raw32ToHex(std::string_view raw) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(raw.size() * 2);
    for (const unsigned char b : raw) {
        out.push_back(kHex[(b >> 4) & 0xFu]);
        out.push_back(kHex[b & 0xFu]);
    }
    return out;
}

bool isAsciiAlpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isSafeArchivePath(std::string_view path, std::string& reason) {
    if (path.empty()) {
        reason = "empty entry path";
        return false;
    }
    if (path.size() > 512) {
        reason = "entry path exceeds maximum length";
        return false;
    }
    if (path.find('\0') != std::string_view::npos) {
        reason = "entry path contains NUL byte";
        return false;
    }
    if (path.find('\\') != std::string_view::npos) {
        reason = "entry path contains backslash";
        return false;
    }
    if (path.front() == '/') {
        reason = "entry path must not start with '/'";
        return false;
    }
    if (path.size() >= 2 && isAsciiAlpha(path[0]) && path[1] == ':') {
        reason = "entry path must not contain drive prefix";
        return false;
    }
    std::size_t pos = 0;
    while (pos <= path.size()) {
        const std::size_t slash = path.find('/', pos);
        const std::size_t end = (slash == std::string_view::npos) ? path.size() : slash;
        const std::string_view seg = path.substr(pos, end - pos);
        if (seg.empty()) {
            reason = "entry path contains empty segment or trailing slash";
            return false;
        }
        if (seg == "." || seg == "..") {
            reason = "entry path contains traversal segment";
            return false;
        }
        if (slash == std::string_view::npos) break;
        pos = slash + 1;
    }
    return true;
}

std::string trimView(std::string_view sv) {
    std::size_t b = 0;
    std::size_t e = sv.size();
    while (b < e && (sv[b] == ' ' || sv[b] == '\t' || sv[b] == '\r')) ++b;
    while (e > b && (sv[e - 1] == ' ' || sv[e - 1] == '\t' || sv[e - 1] == '\r')) --e;
    return std::string(sv.substr(b, e - b));
}

std::string unquoteToml(std::string_view raw) {
    const std::string s = trimView(raw);
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') ||
                          (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

bool parseDependencySpec(std::string_view nameView, std::string_view specView, StashDependency& dep, std::string& error) {
    const std::string keyName = unquoteToml(nameView);
    const std::string spec = unquoteToml(specView);
    if (keyName.empty()) {
        error = "empty dependency name in stashes manifest";
        return false;
    }
    const auto atPos = spec.find('@');
    std::string verAndHash;
    if (atPos != std::string::npos && atPos > 0) {
        dep.name = spec.substr(0, atPos);
        verAndHash = spec.substr(atPos + 1);
    } else {
        dep.name = keyName;
        verAndHash = spec;
    }
    const auto hashPos = verAndHash.find('#');
    dep.version = hashPos == std::string::npos ? verAndHash : verAndHash.substr(0, hashPos);
    dep.sha256Hex = hashPos == std::string::npos ? std::string{} : verAndHash.substr(hashPos + 1);
    if (dep.version.empty()) {
        error = "dependency '" + dep.name + "' missing required version";
        return false;
    }
    if (!dep.sha256Hex.empty()) {
        if (dep.sha256Hex.size() != 64 || !std::all_of(dep.sha256Hex.begin(), dep.sha256Hex.end(),
            [](unsigned char ch) { return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'); })) {
            error = "dependency '" + dep.name + "' has invalid sha256 pin";
            return false;
        }
    }
    return true;
}

bool parseStashesToml(std::string_view toml, StashManifest& out, std::string& error) {
    out = StashManifest{};
    out.abiVersion = 0;
    out.languageVersion.clear();
    std::string section;
    std::size_t pos = 0;
    while (pos < toml.size()) {
        std::size_t nl = toml.find('\n', pos);
        if (nl == std::string_view::npos) nl = toml.size();
        std::string line = trimView(toml.substr(pos, nl - pos));
        pos = nl + 1;
        if (line.empty() || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            section = trimView(std::string_view(line.data() + 1, line.size() - 2));
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            error = "malformed stashes.toml line: " + line;
            return false;
        }
        const std::string key = trimView(std::string_view(line).substr(0, eq));
        const std::string val = trimView(std::string_view(line).substr(eq + 1));
        if (section == "dependencies") {
            StashDependency dep;
            if (!parseDependencySpec(key, val, dep, error)) return false;
            out.dependencies.push_back(std::move(dep));
            continue;
        }
        if (key == "name") out.name = unquoteToml(val);
        else if (key == "version") out.version = unquoteToml(val);
        else if (key == "language_version") out.languageVersion = unquoteToml(val);
        else if (key == "abi_version") {
            const std::string s = unquoteToml(val);
            if (s.empty()) {
                error = "empty abi_version in stashes.toml";
                return false;
            }
            for (const char ch : s) {
                if (ch < '0' || ch > '9') {
                    error = "invalid abi_version in stashes.toml: " + s;
                    return false;
                }
            }
            out.abiVersion = static_cast<std::uint32_t>(std::stoul(s));
        } else if (key == "entry") out.entry = unquoteToml(val);
        else if (key == "exports") {
            if (val.size() < 2 || val.front() != '[' || val.back() != ']') {
                error = "malformed exports list in stashes.toml";
                return false;
            }
            const std::string_view inner(val.data() + 1, val.size() - 2);
            std::size_t cur = 0;
            while (cur < inner.size()) {
                std::size_t comma = inner.find(',', cur);
                if (comma == std::string_view::npos) comma = inner.size();
                const std::string item = unquoteToml(inner.substr(cur, comma - cur));
                if (!item.empty()) out.exports.push_back(item);
                cur = comma + 1;
            }
        }
    }
    if (out.name.empty() || out.version.empty() || out.entry.empty()) {
        error = "stashes.toml missing required name, version, or entry";
        return false;
    }
    if (out.abiVersion != 2) {
        error = "incompatible .stash ABI version: expected 2, got " + std::to_string(out.abiVersion);
        return false;
    }
    const bool langOk = (out.languageVersion == "0.1.5" || out.languageVersion == "0.1.5.1" || out.languageVersion == "0.1.5.2" || out.languageVersion == "0.1.5.3" || out.languageVersion == "0.1.5.4" || out.languageVersion == "0.1.5.5" || out.languageVersion == "0.1.5.6" || out.languageVersion == "0.1.5.7" || out.languageVersion == "0.1.6");
    if (!langOk) {
        error = "incompatible .stash language_version: expected supported 0.1.5-0.1.5.7 or 0.1.6, got '" +
                out.languageVersion + "'";
        return false;
    }
    std::string pathErr;
    if (!isSafeArchivePath(out.entry, pathErr)) {
        error = "unsafe manifest entry path '" + out.entry + "': " + pathErr;
        return false;
    }
    for (const auto& exp : out.exports) {
        if (!isSafeArchivePath(exp, pathErr)) {
            error = "unsafe manifest export path '" + exp + "': " + pathErr;
            return false;
        }
    }
    std::sort(out.dependencies.begin(), out.dependencies.end(),
              [](const StashDependency& a, const StashDependency& b) {
                  return a.name < b.name;
              });
    return true;
}

std::string serializeStashesToml(const StashManifest& m) {
    std::ostringstream out;
    out << "name = \"" << m.name << "\"\n"
        << "version = \"" << m.version << "\"\n"
        << "language_version = \"" << (m.languageVersion.empty() ? "0.1.6" : m.languageVersion) << "\"\n"
        << "abi_version = " << (m.abiVersion == 0 ? 2u : m.abiVersion) << "\n"
        << "entry = \"" << m.entry << "\"\n"
        << "exports = [";
    for (std::size_t i = 0; i < m.exports.size(); ++i) {
        if (i > 0) out << ", ";
        out << "\"" << m.exports[i] << "\"";
    }
    out << "]\n";
    if (!m.dependencies.empty()) {
        auto deps = m.dependencies;
        std::sort(deps.begin(), deps.end(),
                  [](const StashDependency& a, const StashDependency& b) {
                      return a.name < b.name;
                  });
        out << "\n[dependencies]\n";
        for (const auto& dep : deps) {
            out << "\"" << dep.name << "\" = \"" << dep.version;
            if (!dep.sha256Hex.empty()) out << "#" << dep.sha256Hex;
            out << "\"\n";
        }
    }
    return out.str();
}

} // namespace

const StashEntry* StashArchive::findEntry(std::string_view path) const {
    for (const auto& e : entries) {
        if (e.path == path) return &e;
    }
    return nullptr;
}

std::string buildStashArchive(const StashManifest& manifest,
                            const std::vector<std::pair<std::string, std::string>>& files) {
    std::string pathErr;
    if (!isSafeArchivePath(manifest.entry, pathErr)) {
        throw std::runtime_error("unsafe manifest entry path: " + pathErr);
    }
    for (const auto& exp : manifest.exports) {
        if (!isSafeArchivePath(exp, pathErr)) {
            throw std::runtime_error("unsafe manifest export path: " + pathErr);
        }
    }
    if (files.empty() || files.size() > kStashMaxEntries) {
        throw std::runtime_error("invalid .stash entry count");
    }
    const std::string toml = serializeStashesToml(manifest);
    std::string payload;
    std::string entryTable;
    entryTable.reserve(files.size() * kStashEntrySize);

    for (const auto& [relPath, content] : files) {
        if (!isSafeArchivePath(relPath, pathErr)) {
            throw std::runtime_error("unsafe .stash entry path '" + relPath + "': " + pathErr);
        }
        const std::uint32_t pathOff = static_cast<std::uint32_t>(payload.size());
        const std::uint32_t pathLen = static_cast<std::uint32_t>(relPath.size());
        payload.append(relPath);
        const std::uint32_t dataOff = static_cast<std::uint32_t>(payload.size());
        const std::uint32_t dataLen = static_cast<std::uint32_t>(content.size());
        payload.append(content);

        const std::uint32_t entryAdler = adler32(content);
        const std::string entryShaRaw = hexToRaw32(sha256(content));

        writeU32Le(entryTable, pathOff);
        writeU32Le(entryTable, pathLen);
        writeU32Le(entryTable, dataOff);
        writeU32Le(entryTable, dataLen);
        writeU32Le(entryTable, entryAdler);
        writeU32Le(entryTable, 0u);
        entryTable.append(entryShaRaw);
    }

    const std::uint32_t manifestOffset = static_cast<std::uint32_t>(kStashHeaderSize);
    const std::uint32_t manifestLength = static_cast<std::uint32_t>(toml.size());
    const std::uint32_t entryTableOffset = manifestOffset + manifestLength;
    const std::uint32_t entryCount = static_cast<std::uint32_t>(files.size());
    const std::uint32_t payloadOffset =
        entryTableOffset + static_cast<std::uint32_t>(entryTable.size());
    const std::uint32_t payloadLength = static_cast<std::uint32_t>(payload.size());

    std::string hdrPrefix;
    hdrPrefix.reserve(40);
    hdrPrefix.append("STASH\x01", 4);
    writeU16Le(hdrPrefix, 1u);
    writeU16Le(hdrPrefix, 0u);
    writeU32Le(hdrPrefix, manifestOffset);
    writeU32Le(hdrPrefix, manifestLength);
    writeU32Le(hdrPrefix, entryTableOffset);
    writeU32Le(hdrPrefix, entryCount);
    writeU32Le(hdrPrefix, payloadOffset);
    writeU32Le(hdrPrefix, payloadLength);

    std::uint32_t frameAdler = adler32Update(1u, hdrPrefix);
    frameAdler = adler32Update(frameAdler, toml);
    frameAdler = adler32Update(frameAdler, entryTable);
    frameAdler = adler32Update(frameAdler, payload);

    writeU32Le(hdrPrefix, frameAdler);
    writeU32Le(hdrPrefix, 0u);

    Sha256 fullHash;
    fullHash.update(hdrPrefix);
    fullHash.update(toml);
    fullHash.update(entryTable);
    fullHash.update(payload);
    const std::string contentShaRaw = hexToRaw32(fullHash.finish());

    std::string out;
    out.reserve(kStashHeaderSize + toml.size() + entryTable.size() + payload.size());
    out.append(hdrPrefix);
    out.append(contentShaRaw);
    out.append(toml);
    out.append(entryTable);
    out.append(payload);
    return out;
}

namespace {

struct BitStream {
    std::string_view src;
    std::size_t bytePos = 0;
    std::uint32_t bitBuf = 0;
    int bitCount = 0;

    bool readBits(int n, std::uint32_t& val) {
        while (bitCount < n) {
            if (bytePos >= src.size()) return false;
            bitBuf |= static_cast<std::uint32_t>(static_cast<unsigned char>(src[bytePos++])) << bitCount;
            bitCount += 8;
        }
        val = bitBuf & ((1u << n) - 1u);
        bitBuf >>= n;
        bitCount -= n;
        return true;
    }

    void alignToByte() {
        const int drop = bitCount & 7;
        bitBuf >>= drop;
        bitCount -= drop;
    }

    bool readBytes(std::size_t n, std::string_view& slice) {
        alignToByte();
        if (bitCount != 0) {
            const std::size_t availBits = static_cast<std::size_t>(bitCount / 8);
            if (availBits <= bytePos) bytePos -= availBits;
            bitBuf = 0;
            bitCount = 0;
        }
        if (bytePos + n > src.size()) return false;
        slice = src.substr(bytePos, n);
        bytePos += n;
        return true;
    }
};

struct HuffTable {
    std::array<int, 16> count{};
    std::array<int, 320> symbols{};
    bool build(const int* lengths, int numSyms) {
        count.fill(0);
        symbols.fill(0);
        for (int i = 0; i < numSyms; ++i) {
            if (lengths[i] < 0 || lengths[i] > 15) return false;
            if (lengths[i] > 0) count[static_cast<std::size_t>(lengths[i])]++;
        }
        int offs[16]{};
        int sum = 0;
        for (int bits = 1; bits <= 15; ++bits) {
            offs[bits] = sum;
            sum += count[static_cast<std::size_t>(bits)];
        }
        if (sum > 320) return false;
        for (int sym = 0; sym < numSyms; ++sym) {
            const int len = lengths[sym];
            if (len > 0) symbols[static_cast<std::size_t>(offs[len]++)] = sym;
        }
        return true;
    }
    bool decode(BitStream& bs, int& sym) const {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= 15; ++len) {
            std::uint32_t b = 0;
            if (!bs.readBits(1, b)) return false;
            code |= static_cast<int>(b);
            const int cnt = count[static_cast<std::size_t>(len)];
            if (code - cnt < first) {
                sym = symbols[static_cast<std::size_t>(index + (code - first))];
                return true;
            }
            index += cnt;
            first += cnt;
            first <<= 1;
            code <<= 1;
        }
        return false;
    }
};

bool inflateDeflate(BitStream& bs, std::string& out, std::size_t maxOutBytes, std::string& error) {
    static constexpr int kLenBase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static constexpr int kLenExtra[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static constexpr int kDistBase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static constexpr int kDistExtra[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    static constexpr int kClOrder[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};

    std::uint32_t bfinal = 0;
    do {
        std::uint32_t btype = 0;
        if (!bs.readBits(1, bfinal) || !bs.readBits(2, btype)) {
            error = "truncated gzip deflate block header";
            return false;
        }
        if (btype == 0) {
            std::string_view hdr;
            if (!bs.readBytes(4, hdr)) {
                error = "truncated gzip stored block header";
                return false;
            }
            const std::uint16_t len = static_cast<std::uint16_t>(static_cast<unsigned char>(hdr[0]) | (static_cast<unsigned char>(hdr[1]) << 8));
            const std::uint16_t nlen = static_cast<std::uint16_t>(static_cast<unsigned char>(hdr[2]) | (static_cast<unsigned char>(hdr[3]) << 8));
            if (static_cast<std::uint16_t>(len ^ 0xFFFFu) != nlen) {
                error = "corrupt gzip stored block length complement";
                return false;
            }
            if (out.size() + len > maxOutBytes) {
                error = "gzip .stash uncompressed payload exceeds limit";
                return false;
            }
            std::string_view block;
            if (!bs.readBytes(len, block)) {
                error = "truncated gzip stored block payload";
                return false;
            }
            out.append(block);
            continue;
        }
        if (btype == 3) {
            error = "invalid deflate block type 3 in .stash";
            return false;
        }
        HuffTable litLenTab, distTab;
        if (btype == 1) {
            int ll[288]{}, dl[32]{};
            for (int i = 0; i <= 143; ++i) ll[i] = 8;
            for (int i = 144; i <= 255; ++i) ll[i] = 9;
            for (int i = 256; i <= 279; ++i) ll[i] = 7;
            for (int i = 280; i <= 287; ++i) ll[i] = 8;
            for (int i = 0; i < 32; ++i) dl[i] = 5;
            if (!litLenTab.build(ll, 288) || !distTab.build(dl, 32)) return false;
        } else {
            std::uint32_t hlit = 0, hdist = 0, hclen = 0;
            if (!bs.readBits(5, hlit) || !bs.readBits(5, hdist) || !bs.readBits(4, hclen)) {
                error = "truncated dynamic deflate header";
                return false;
            }
            const int nLit = static_cast<int>(hlit) + 257;
            const int nDist = static_cast<int>(hdist) + 1;
            const int nCl = static_cast<int>(hclen) + 4;
            if (nLit > 286 || nDist > 30) {
                error = "invalid dynamic deflate alphabet sizes";
                return false;
            }
            int clLens[19]{};
            for (int i = 0; i < nCl; ++i) {
                std::uint32_t v = 0;
                if (!bs.readBits(3, v)) return false;
                clLens[kClOrder[i]] = static_cast<int>(v);
            }
            HuffTable clTab;
            if (!clTab.build(clLens, 19)) {
                error = "invalid deflate code-length table";
                return false;
            }
            std::vector<int> lens(static_cast<std::size_t>(nLit + nDist), 0);
            int idx = 0;
            while (idx < nLit + nDist) {
                int sym = 0;
                if (!clTab.decode(bs, sym)) {
                    error = "invalid deflate code-length symbol";
                    return false;
                }
                if (sym < 16) {
                    lens[static_cast<std::size_t>(idx++)] = sym;
                } else {
                    int rep = 0;
                    int val = 0;
                    std::uint32_t ex = 0;
                    if (sym == 16) {
                        if (idx == 0 || !bs.readBits(2, ex)) return false;
                        val = lens[static_cast<std::size_t>(idx - 1)];
                        rep = 3 + static_cast<int>(ex);
                    } else if (sym == 17) {
                        if (!bs.readBits(3, ex)) return false;
                        rep = 3 + static_cast<int>(ex);
                    } else {
                        if (!bs.readBits(7, ex)) return false;
                        rep = 11 + static_cast<int>(ex);
                    }
                    if (idx + rep > nLit + nDist) {
                        error = "corrupt deflate repeat length";
                        return false;
                    }
                    while (rep-- > 0) lens[static_cast<std::size_t>(idx++)] = val;
                }
            }
            if (!litLenTab.build(lens.data(), nLit) || !distTab.build(lens.data() + nLit, nDist)) {
                error = "invalid dynamic Huffman table in .stash";
                return false;
            }
        }
        for (;;) {
            int sym = 0;
            if (!litLenTab.decode(bs, sym)) {
                error = "corrupt Huffman stream in .stash";
                return false;
            }
            if (sym < 256) {
                if (out.size() + 1 > maxOutBytes) {
                    error = "gzip .stash uncompressed payload exceeds limit";
                    return false;
                }
                out.push_back(static_cast<char>(sym));
            } else if (sym == 256) {
                break;
            } else {
                const int lIdx = sym - 257;
                if (lIdx < 0 || lIdx >= 29) {
                    error = "invalid deflate length symbol";
                    return false;
                }
                std::uint32_t lEx = 0;
                if (kLenExtra[lIdx] > 0 && !bs.readBits(kLenExtra[lIdx], lEx)) return false;
                const std::size_t matchLen = static_cast<std::size_t>(kLenBase[lIdx] + static_cast<int>(lEx));
                int dSym = 0;
                if (!distTab.decode(bs, dSym) || dSym < 0 || dSym >= 30) {
                    error = "invalid deflate distance symbol";
                    return false;
                }
                std::uint32_t dEx = 0;
                if (kDistExtra[dSym] > 0 && !bs.readBits(kDistExtra[dSym], dEx)) return false;
                const std::size_t dist = static_cast<std::size_t>(kDistBase[dSym] + static_cast<int>(dEx));
                if (dist == 0 || dist > out.size() || out.size() + matchLen > maxOutBytes) {
                    error = "corrupt deflate back-reference in .stash";
                    return false;
                }
                for (std::size_t k = 0; k < matchLen; ++k) {
                    out.push_back(out[out.size() - dist]);
                }
            }
        }
    } while (!bfinal);
    return true;
}

bool gunzipArchiveBytes(std::string_view gz, std::string& tarOut, std::string& error) {
    if (gz.size() < 18 || static_cast<unsigned char>(gz[0]) != 0x1fu ||
        static_cast<unsigned char>(gz[1]) != 0x8bu || static_cast<unsigned char>(gz[2]) != 8u) {
        error = "invalid gzip header in .stash";
        return false;
    }
    const unsigned char flg = static_cast<unsigned char>(gz[3]);
    std::size_t pos = 10;
    if (flg & 0x04u) {
        if (pos + 2 > gz.size()) { error = "truncated gzip FEXTRA"; return false; }
        const std::size_t xlen = static_cast<unsigned char>(gz[pos]) | (static_cast<std::size_t>(static_cast<unsigned char>(gz[pos + 1])) << 8);
        pos += 2;
        if (pos + xlen > gz.size()) { error = "truncated gzip FEXTRA data"; return false; }
        pos += xlen;
    }
    if (flg & 0x08u) {
        while (pos < gz.size() && gz[pos] != '\0') ++pos;
        if (pos >= gz.size()) { error = "unterminated gzip FNAME"; return false; }
        ++pos;
    }
    if (flg & 0x10u) {
        while (pos < gz.size() && gz[pos] != '\0') ++pos;
        if (pos >= gz.size()) { error = "unterminated gzip FCOMMENT"; return false; }
        ++pos;
    }
    if (flg & 0x02u) {
        if (pos + 2 > gz.size()) { error = "truncated gzip FHCRC"; return false; }
        pos += 2;
    }
    if (pos + 8 > gz.size()) { error = "truncated gzip payload/trailer"; return false; }
    BitStream bs{gz.substr(0, gz.size() - 8), pos, 0u, 0};
    tarOut.clear();
    if (!inflateDeflate(bs, tarOut, 64u * 1024u * 1024u, error)) return false;
    std::string_view trailer;
    bs.src = gz;
    if (!bs.readBytes(8, trailer) || bs.bytePos != gz.size()) {
        error = "trailing bytes or invalid gzip trailer in .stash";
        return false;
    }
    const std::uint32_t expectedCrc = readU32Le(trailer, 0);
    const std::uint32_t expectedSize = readU32Le(trailer, 4);
    if (crc32(tarOut) != expectedCrc) {
        error = "corrupt gzip .stash archive: CRC32 mismatch";
        return false;
    }
    if ((static_cast<std::uint32_t>(tarOut.size()) & 0xFFFFFFFFu) != expectedSize) {
        error = "corrupt gzip .stash archive: ISIZE mismatch";
        return false;
    }
    return true;
}

bool parsePackageNoqeriManifest(std::string_view text, StashManifest& out, std::string& error) {
    out = StashManifest{};
    out.abiVersion = 2;
    out.languageVersion = "0.1.6";
    bool inDeps = false;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) nl = text.size();
        std::string line = trimView(text.substr(pos, nl - pos));
        pos = nl + 1;
        if (line.empty() || line.rfind("//", 0) == 0 || line[0] == '#') continue;
        if (line == "}") { inDeps = false; continue; }
        if (line.rfind("dependencies", 0) == 0 && line.find('{') != std::string::npos) {
            inDeps = true;
            continue;
        }
        if (line.rfind("package", 0) == 0 && line.find('{') != std::string::npos) continue;
        const std::size_t colon = line.find(':');
        const std::size_t eq = line.find('=');
        const std::size_t sep = (colon != std::string::npos && (eq == std::string::npos || colon < eq)) ? colon : eq;
        if (sep == std::string::npos) continue;
        const std::string key = trimView(std::string_view(line).substr(0, sep));
        const std::string val = trimView(std::string_view(line).substr(sep + 1));
        if (inDeps) {
            StashDependency dep;
            if (!parseDependencySpec(key, val, dep, error)) return false;
            out.dependencies.push_back(std::move(dep));
            continue;
        }
        if (key == "name") out.name = unquoteToml(val);
        else if (key == "version") out.version = unquoteToml(val);
        else if (key == "entry") out.entry = unquoteToml(val);
        else if (key == "language_version") out.languageVersion = unquoteToml(val);
        else if (key == "abi_version") {
            const std::string s = unquoteToml(val);
            if (!s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return c >= '0' && c <= '9'; })) {
                out.abiVersion = static_cast<std::uint32_t>(std::stoul(s));
            }
        }
    }
    if (out.name.empty() || out.version.empty() || out.entry.empty()) {
        error = "package.noqeri in .stash archive missing name, version, or entry";
        return false;
    }
    std::sort(out.dependencies.begin(), out.dependencies.end(),
              [](const StashDependency& a, const StashDependency& b) { return a.name < b.name; });
    return true;
}

bool loadGzipUstarStash(std::string_view bytes, StashArchive& out, std::string& error) {
    std::string tarBytes;
    if (!gunzipArchiveBytes(bytes, tarBytes, error)) return false;
    if (tarBytes.size() % 512 != 0) {
        error = "malformed ustar payload alignment in .stash";
        return false;
    }
    std::size_t off = 0;
    while (off + 512 <= tarBytes.size()) {
        const std::string_view hdr(tarBytes.data() + off, 512);
        off += 512;
        bool allZero = true;
        for (const char ch : hdr) {
            if (ch != '\0') { allZero = false; break; }
        }
        if (allZero) break;

        auto readOctal = [&](std::size_t start, std::size_t width, std::uint64_t& val) -> bool {
            std::string_view f = hdr.substr(start, width);
            std::size_t b = 0;
            while (b < f.size() && (f[b] == ' ' || f[b] == '\0')) ++b;
            std::size_t e = b;
            while (e < f.size() && f[e] >= '0' && f[e] <= '7') ++e;
            if (b == e) { val = 0; return true; }
            std::uint64_t acc = 0;
            for (std::size_t k = b; k < e; ++k) acc = (acc << 3) | static_cast<std::uint64_t>(f[k] - '0');
            val = acc;
            return true;
        };

        std::uint64_t expectedSum = 0;
        readOctal(148, 8, expectedSum);
        std::uint32_t unsignedSum = 0;
        for (std::size_t k = 0; k < 512; ++k) {
            unsignedSum += (k >= 148 && k < 156) ? static_cast<unsigned char>(' ') : static_cast<unsigned char>(hdr[k]);
        }
        if (unsignedSum != expectedSum) {
            error = "corrupt ustar header checksum in .stash";
            return false;
        }
        const char typeFlag = hdr[156];
        if (typeFlag == '1' || typeFlag == '2') {
            error = "refusing symlink/hardlink entry in .stash";
            return false;
        }
        std::string name;
        for (std::size_t k = 0; k < 100 && hdr[k] != '\0'; ++k) name.push_back(hdr[k]);
        std::string prefix;
        for (std::size_t k = 345; k < 500 && hdr[k] != '\0'; ++k) prefix.push_back(hdr[k]);
        const std::string relPath = prefix.empty() ? name : (prefix + "/" + name);
        std::uint64_t fileSize = 0;
        readOctal(124, 12, fileSize);
        const std::uint64_t padded = ((fileSize + 511u) / 512u) * 512u;
        if (off + padded > tarBytes.size()) {
            error = "truncated ustar file data in .stash";
            return false;
        }
        const std::string_view fileData(tarBytes.data() + off, static_cast<std::size_t>(fileSize));
        off += static_cast<std::size_t>(padded);
        if (typeFlag != '0' && typeFlag != '\0') continue;

        std::string pathErr;
        if (!isSafeArchivePath(relPath, pathErr)) {
            error = "unsafe .stash entry path '" + relPath + "': " + pathErr;
            return false;
        }
        if (out.findEntry(relPath) != nullptr) {
            error = "duplicate .stash entry path: " + relPath;
            return false;
        }
        if (out.entries.size() >= kStashMaxEntries) {
            error = "too many entries in .stash archive";
            return false;
        }
        StashEntry entry;
        entry.path = relPath;
        entry.data = std::string(fileData);
        entry.adler32 = adler32(fileData);
        entry.sha256Hex = sha256(fileData);
        out.entries.push_back(std::move(entry));
    }
    const StashEntry* pkgEntry = out.findEntry("package.noqeri");
    if (!pkgEntry) {
        error = "gzip .stash archive missing package.noqeri";
        return false;
    }
    if (!parsePackageNoqeriManifest(pkgEntry->data, out.manifest, error)) return false;
    if (out.manifest.abiVersion != 2 ||
        (out.manifest.languageVersion != "0.1.5" && out.manifest.languageVersion != "0.1.5.1" && out.manifest.languageVersion != "0.1.5.2" && out.manifest.languageVersion != "0.1.5.3" && out.manifest.languageVersion != "0.1.5.4" && out.manifest.languageVersion != "0.1.5.5" && out.manifest.languageVersion != "0.1.5.6" && out.manifest.languageVersion != "0.1.5.7" && out.manifest.languageVersion != "0.1.6")) {
        error = "incompatible .stash ABI/language version";
        return false;
    }
    if (out.findEntry(out.manifest.entry) == nullptr) {
        error = ".stash archive missing declared entry module: " + out.manifest.entry;
        return false;
    }
    for (const auto& entry : out.entries) {
        if (entry.path.size() > 7 && entry.path.substr(entry.path.size() - 7) == ".noqeri" &&
            entry.path != "package.noqeri") {
            out.manifest.exports.push_back(entry.path);
        }
    }
    out.archiveSha256Hex = sha256(bytes);
    return true;
}

} // namespace

bool loadStashArchiveFromBytes(std::string_view bytes, StashArchive& out, std::string& error) {
    out = StashArchive{};
    if (bytes.size() >= 18 && static_cast<unsigned char>(bytes[0]) == 0x1fu &&
        static_cast<unsigned char>(bytes[1]) == 0x8bu) {
        return loadGzipUstarStash(bytes, out, error);
    }
    if (bytes.size() < kStashHeaderSize) {
        error = "malformed .stash archive: header shorter than 72 bytes";
        return false;
    }
    if (bytes.substr(0, 4) != std::string_view("STASH\x01", 4)) {
        error = "invalid .stash magic header (expected STASH\\x01 or gzip)";
        return false;
    }
    const std::uint16_t formatVersion = readU16Le(bytes, 4);
    const std::uint16_t flags = readU16Le(bytes, 6);
    if (formatVersion != 1u) {
        error = "unsupported .stash format version: " + std::to_string(formatVersion);
        return false;
    }
    if (flags != 0u) {
        error = "unsupported .stash flags: " + std::to_string(flags);
        return false;
    }
    const std::uint32_t manifestOffset = readU32Le(bytes, 8);
    const std::uint32_t manifestLength = readU32Le(bytes, 12);
    const std::uint32_t entryTableOffset = readU32Le(bytes, 16);
    const std::uint32_t entryCount = readU32Le(bytes, 20);
    const std::uint32_t payloadOffset = readU32Le(bytes, 24);
    const std::uint32_t payloadLength = readU32Le(bytes, 28);
    const std::uint32_t expectedAdler = readU32Le(bytes, 32);
    const std::uint32_t reserved = readU32Le(bytes, 36);
    if (reserved != 0u) {
        error = "malformed .stash header: non-zero reserved field";
        return false;
    }
    const std::string expectedShaHex = raw32ToHex(bytes.substr(40, 32));

    const std::uint64_t totalSize = bytes.size();
    if (manifestOffset < kStashHeaderSize || manifestLength == 0 ||
        manifestLength > kStashMaxManifest ||
        static_cast<std::uint64_t>(manifestOffset) + manifestLength > totalSize) {
        error = "malformed .stash archive: invalid manifest offset/length";
        return false;
    }
    const std::uint64_t manifestEnd = static_cast<std::uint64_t>(manifestOffset) + manifestLength;
    if (entryCount == 0 || entryCount > kStashMaxEntries ||
        entryTableOffset < manifestEnd ||
        static_cast<std::uint64_t>(entryTableOffset) + static_cast<std::uint64_t>(entryCount) * kStashEntrySize > totalSize) {
        error = "malformed .stash archive: invalid entry table offset/count";
        return false;
    }
    const std::uint64_t entryTableEnd =
        static_cast<std::uint64_t>(entryTableOffset) + static_cast<std::uint64_t>(entryCount) * kStashEntrySize;
    if (payloadOffset < entryTableEnd || payloadLength > kStashMaxPayload ||
        static_cast<std::uint64_t>(payloadOffset) + payloadLength > totalSize) {
        error = "malformed .stash archive: invalid payload offset/length";
        return false;
    }
    const std::string_view manifestSlice = bytes.substr(manifestOffset, manifestLength);
    const std::string_view tableSlice =
        bytes.substr(entryTableOffset, static_cast<std::size_t>(entryCount) * kStashEntrySize);
    const std::string_view payloadSlice = bytes.substr(payloadOffset, payloadLength);

    std::uint32_t actualAdler = adler32Update(1u, bytes.substr(0, 32));
    actualAdler = adler32Update(actualAdler, manifestSlice);
    actualAdler = adler32Update(actualAdler, tableSlice);
    actualAdler = adler32Update(actualAdler, payloadSlice);
    if (actualAdler != expectedAdler) {
        error = "corrupt .stash archive: adler32 frame checksum mismatch";
        return false;
    }

    Sha256 fullHash;
    fullHash.update(bytes.substr(0, 40));
    fullHash.update(manifestSlice);
    fullHash.update(tableSlice);
    fullHash.update(payloadSlice);
    const std::string actualShaHex = fullHash.finish();
    if (actualShaHex != expectedShaHex) {
        error = "corrupt .stash archive: SHA-256 content checksum mismatch";
        return false;
    }

    if (!parseStashesToml(manifestSlice, out.manifest, error)) {
        return false;
    }

    out.entries.reserve(entryCount);
    for (std::uint32_t idx = 0; idx < entryCount; ++idx) {
        const std::size_t recOff = static_cast<std::size_t>(idx) * kStashEntrySize;
        const std::uint32_t pathOff = readU32Le(tableSlice, recOff + 0);
        const std::uint32_t pathLen = readU32Le(tableSlice, recOff + 4);
        const std::uint32_t dataOff = readU32Le(tableSlice, recOff + 8);
        const std::uint32_t dataLen = readU32Le(tableSlice, recOff + 12);
        const std::uint32_t recAdler = readU32Le(tableSlice, recOff + 16);
        const std::uint32_t recReserved = readU32Le(tableSlice, recOff + 20);
        const std::string recShaHex = raw32ToHex(tableSlice.substr(recOff + 24, 32));
        if (recReserved != 0u) {
            error = "malformed .stash entry record: non-zero reserved field";
            return false;
        }
        if (pathLen == 0 || pathLen > 512 ||
            static_cast<std::uint64_t>(pathOff) + pathLen > payloadLength ||
            static_cast<std::uint64_t>(dataOff) + dataLen > payloadLength) {
            error = "malformed .stash entry bounds";
            return false;
        }
        const std::string_view entryPath = payloadSlice.substr(pathOff, pathLen);
        std::string pathErr;
        if (!isSafeArchivePath(entryPath, pathErr)) {
            error = "unsafe .stash entry path '" + std::string(entryPath) + "': " + pathErr;
            return false;
        }
        if (out.findEntry(entryPath) != nullptr) {
            error = "duplicate .stash entry path: " + std::string(entryPath);
            return false;
        }
        const std::string_view entryData = payloadSlice.substr(dataOff, dataLen);
        if (adler32(entryData) != recAdler) {
            error = "corrupt .stash entry '" + std::string(entryPath) + "': adler32 mismatch";
            return false;
        }
        const std::string actualEntrySha = sha256(entryData);
        if (actualEntrySha != recShaHex) {
            error = "corrupt .stash entry '" + std::string(entryPath) + "': SHA-256 mismatch";
            return false;
        }
        StashEntry entry;
        entry.path = std::string(entryPath);
        entry.data = std::string(entryData);
        entry.adler32 = recAdler;
        entry.sha256Hex = actualEntrySha;
        out.entries.push_back(std::move(entry));
    }

    if (out.findEntry(out.manifest.entry) == nullptr) {
        error = ".stash archive missing declared entry module: " + out.manifest.entry;
        return false;
    }
    for (const auto& exp : out.manifest.exports) {
        if (out.findEntry(exp) == nullptr) {
            error = ".stash archive missing declared export module: " + exp;
            return false;
        }
    }
    out.archiveSha256Hex = sha256(bytes);
    return true;
}

bool loadStashArchiveFromFile(const std::filesystem::path& path, StashArchive& out, std::string& error) {
    out = StashArchive{};
    std::error_code ec;
    const auto st = fs::symlink_status(path, ec);
    if (ec || !fs::exists(st)) {
        error = "cannot inspect .stash archive: " + path.string();
        return false;
    }
    if (fs::is_symlink(st)) {
        error = "refusing symlink .stash archive path: " + path.string();
        return false;
    }
    if (!fs::is_regular_file(st)) {
        error = ".stash archive path is not a regular file: " + path.string();
        return false;
    }
    const auto fsize = fs::file_size(path, ec);
    if (ec || fsize > kStashMaxManifest + kStashMaxPayload + kStashHeaderSize + 1024u * 1024u) {
        error = ".stash archive size invalid or exceeds limit: " + path.string();
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open .stash archive: " + path.string();
        return false;
    }
    std::string bytes(static_cast<std::size_t>(fsize), '\0');
    if (fsize > 0 && !in.read(bytes.data(), static_cast<std::streamsize>(fsize))) {
        error = "failed reading .stash archive: " + path.string();
        return false;
    }
    return loadStashArchiveFromBytes(bytes, out, error);
}

} // namespace noqeri_stash
