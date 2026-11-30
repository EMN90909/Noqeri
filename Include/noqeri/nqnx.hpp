#pragma once

// F1/F2/G1 data contract.
//
// NQON is the human-readable manifest/value format. NQNX is its deterministic
// binary container: a 64-byte little-endian header followed by a fixed-width
// section directory and aligned payload sections. The format is intentionally
// independent of the compiler so Tide, Anchor, Weave and Dynamic Precision can
// consume the same bytes from native code, the VM or a web host.

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <regex>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace noe {

class NqonParseError final : public std::runtime_error {
public:
    NqonParseError(std::string message, std::size_t line, std::size_t column)
        : std::runtime_error(std::move(message)), line_(line), column_(column) {}
    std::size_t line() const noexcept { return line_; }
    std::size_t column() const noexcept { return column_; }
private:
    std::size_t line_, column_;
};

class NqonValue {
public:
    struct Array { std::vector<NqonValue> values; };
    struct Object { std::map<std::string, NqonValue> values; };
    using ArrayPtr = std::shared_ptr<Array>;
    using ObjectPtr = std::shared_ptr<Object>;
    using Storage = std::variant<std::monostate, bool, double, std::string, ArrayPtr, ObjectPtr>;

    NqonValue() = default;
    NqonValue(std::nullptr_t) : storage_(std::monostate{}) {}
    NqonValue(bool value) : storage_(value) {}
    NqonValue(double value) : storage_(value) {}
    NqonValue(std::string value) : storage_(std::move(value)) {}
    NqonValue(const char* value) : storage_(std::string(value)) {}

    static NqonValue array() { return NqonValue(ArrayPtr(new Array)); }
    static NqonValue object() { return NqonValue(ObjectPtr(new Object)); }

    bool isNull() const noexcept { return std::holds_alternative<std::monostate>(storage_); }
    bool isBool() const noexcept { return std::holds_alternative<bool>(storage_); }
    bool isNumber() const noexcept { return std::holds_alternative<double>(storage_); }
    bool isString() const noexcept { return std::holds_alternative<std::string>(storage_); }
    bool isArray() const noexcept { return std::holds_alternative<ArrayPtr>(storage_); }
    bool isObject() const noexcept { return std::holds_alternative<ObjectPtr>(storage_); }

    bool asBool() const { return std::get<bool>(storage_); }
    double asNumber() const { return std::get<double>(storage_); }
    const std::string& asString() const { return std::get<std::string>(storage_); }
    std::string& asString() { return std::get<std::string>(storage_); }
    const Array& asArray() const { return *std::get<ArrayPtr>(storage_); }
    Array& asArray() { return *std::get<ArrayPtr>(storage_); }
    const Object& asObject() const { return *std::get<ObjectPtr>(storage_); }
    Object& asObject() { return *std::get<ObjectPtr>(storage_); }

private:
    explicit NqonValue(ArrayPtr value) : storage_(std::move(value)) {}
    explicit NqonValue(ObjectPtr value) : storage_(std::move(value)) {}
    Storage storage_;
};

class NqonParser {
public:
    explicit NqonParser(std::string text, std::string source = "<nqon>")
        : text_(std::move(text)), source_(std::move(source)) {}

    NqonValue parse() {
        skipTrivia();
        NqonValue result = peek() == '{' ? parseObject(true) : parseEntries('\0');
        skipTrivia();
        if (!eof()) fail("unexpected character");
        return result;
    }

private:
    char peek(std::size_t offset = 0) const noexcept {
        const auto at = position_ + offset;
        return at < text_.size() ? text_[at] : '\0';
    }
    bool eof() const noexcept { return position_ >= text_.size(); }
    char advance() {
        if (eof()) return '\0';
        const char value = text_[position_++];
        if (value == '\n') { ++line_; column_ = 1; } else ++column_;
        return value;
    }
    [[noreturn]] void fail(const std::string& message) const {
        throw NqonParseError(source_ + ":" + std::to_string(line_) + ":" +
                             std::to_string(column_) + ": " + message, line_, column_);
    }
    void skipTrivia() {
        for (;;) {
            while (!eof() && std::isspace(static_cast<unsigned char>(peek()))) advance();
            if (peek() == '/' && peek(1) == '/') {
                advance(); advance();
                while (!eof() && peek() != '\n') advance();
                continue;
            }
            if (peek() == '/' && peek(1) == '*') {
                advance(); advance();
                bool closed = false;
                while (!eof()) {
                    if (peek() == '*' && peek(1) == '/') { advance(); advance(); closed = true; break; }
                    advance();
                }
                if (!closed) fail("unterminated block comment");
                continue;
            }
            return;
        }
    }
    static bool identifierStart(char value) {
        return std::isalpha(static_cast<unsigned char>(value)) || value == '_';
    }
    static bool identifierPart(char value) {
        return std::isalnum(static_cast<unsigned char>(value)) || value == '_' || value == '-';
    }
    std::string parseKey() {
        skipTrivia();
        if (peek() == '"') return parseString();
        if (!identifierStart(peek())) fail("expected a key");
        std::string value;
        while (!eof() && identifierPart(peek())) value.push_back(advance());
        return value;
    }
    NqonValue parseEntries(char stop) {
        NqonValue result = NqonValue::object();
        auto& object = result.asObject().values;
        for (;;) {
            skipTrivia();
            if (stop != '\0' && peek() == stop) { advance(); return result; }
            if (eof()) {
                if (stop != '\0') fail("expected '}'");
                return result;
            }
            const std::string key = parseKey();
            skipTrivia();
            NqonValue value;
            if (peek() == '=') { advance(); value = parseValue(); }
            else if (peek() == '{') value = parseObject(true);
            else fail("expected '=' or '{' after key '" + key + "'");
            if (object.find(key) != object.end()) fail("duplicate key '" + key + "'");
            object.emplace(key, std::move(value));
            skipTrivia();
            if (peek() == ',') advance();
        }
    }
    NqonValue parseObject(bool opening) {
        skipTrivia();
        if (opening) {
            if (peek() != '{') fail("expected '{'");
            advance();
        }
        return parseEntries('}');
    }
    NqonValue parseArray() {
        if (advance() != '[') fail("expected '['");
        NqonValue result = NqonValue::array();
        auto& values = result.asArray().values;
        for (;;) {
            skipTrivia();
            if (peek() == ']') { advance(); return result; }
            if (eof()) fail("expected ']'");
            values.push_back(parseValue());
            skipTrivia();
            if (peek() == ',') advance();
        }
    }
    void appendCodePoint(std::string& output, std::uint32_t codePoint) {
        if (codePoint <= 0x7f) output.push_back(static_cast<char>(codePoint));
        else if (codePoint <= 0x7ff) {
            output.push_back(static_cast<char>(0xc0 | (codePoint >> 6)));
            output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
        } else if (codePoint <= 0xffff) {
            output.push_back(static_cast<char>(0xe0 | (codePoint >> 12)));
            output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
        } else if (codePoint <= 0x10ffff) {
            output.push_back(static_cast<char>(0xf0 | (codePoint >> 18)));
            output.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
        } else fail("unicode escape is outside the portable range");
    }
    std::string parseString() {
        if (advance() != '"') fail("expected string");
        std::string output;
        while (!eof()) {
            const char value = advance();
            if (value == '"') return output;
            if (value == '\n' || value == '\r') fail("newline in string literal");
            if (value != '\\') { output.push_back(value); continue; }
            if (eof()) fail("unterminated string escape");
            const char escape = advance();
            switch (escape) {
                case '"': output.push_back('"'); break;
                case '\\': output.push_back('\\'); break;
                case '/': output.push_back('/'); break;
                case 'b': output.push_back('\b'); break;
                case 'f': output.push_back('\f'); break;
                case 'n': output.push_back('\n'); break;
                case 'r': output.push_back('\r'); break;
                case 't': output.push_back('\t'); break;
                case 'u': {
                    std::uint32_t codePoint = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char digit = advance();
                        if (!std::isxdigit(static_cast<unsigned char>(digit))) fail("invalid unicode escape");
                        codePoint = (codePoint << 4) | static_cast<std::uint32_t>(
                            digit >= '0' && digit <= '9' ? digit - '0' :
                            digit >= 'a' && digit <= 'f' ? digit - 'a' + 10 : digit - 'A' + 10);
                    }
                    appendCodePoint(output, codePoint);
                    break;
                }
                default: fail("unknown string escape");
            }
        }
        fail("unterminated string literal");
    }
    NqonValue parseBare() {
        std::string token;
        while (!eof()) {
            const char value = peek();
            if (std::isspace(static_cast<unsigned char>(value)) || value == ',' || value == ']' ||
                value == '}' || value == '=' || value == '{' || value == '[') break;
            if (value == '/' && (peek(1) == '/' || peek(1) == '*')) break;
            token.push_back(advance());
        }
        if (token.empty()) fail("expected a value");
        if (token == "true") return NqonValue(true);
        if (token == "false") return NqonValue(false);
        if (token == "null") return NqonValue(nullptr);
        static const std::regex numberPattern(R"(^-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?$)");
        char* end = nullptr;
        const double number = std::strtod(token.c_str(), &end);
        if (std::regex_match(token, numberPattern) && end == token.c_str() + token.size()) {
            if (!std::isfinite(number)) fail("number is outside the portable range");
            return NqonValue(number);
        }
        return NqonValue(std::move(token));
    }
    NqonValue parseValue() {
        skipTrivia();
        if (peek() == '"') return NqonValue(parseString());
        if (peek() == '{') return parseObject(true);
        if (peek() == '[') return parseArray();
        return parseBare();
    }

    std::string text_, source_;
    std::size_t position_ = 0, line_ = 1, column_ = 1;
};

class NqnxError final : public std::runtime_error {
public:
    explicit NqnxError(const std::string& message) : std::runtime_error(message) {}
};

class BitPackedReader {
public:
    BitPackedReader(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}
    explicit BitPackedReader(const std::vector<std::uint8_t>& bytes) : BitPackedReader(bytes.data(), bytes.size()) {}

    std::size_t bitOffset() const noexcept { return bitOffset_; }
    std::size_t bitsRemaining() const noexcept { return size_ * 8 >= bitOffset_ ? size_ * 8 - bitOffset_ : 0; }
    void alignToByte() noexcept { bitOffset_ = (bitOffset_ + 7) & ~std::size_t{7}; }
    bool readBool() { return readBits(1) != 0; }
    std::uint64_t readUnsigned(unsigned bits) { return readBits(bits); }
    std::int64_t readSigned(unsigned bits) {
        if (bits == 0 || bits > 64) throw NqnxError("signed bit width must be between 1 and 64");
        const std::uint64_t value = readBits(bits);
        if (bits == 64 || (value & (std::uint64_t{1} << (bits - 1))) == 0) return static_cast<std::int64_t>(value);
        return static_cast<std::int64_t>(value | (~std::uint64_t{0} << bits));
    }
    std::uint64_t readBits(unsigned bits) {
        if (bits > 64) throw NqnxError("bit-packed reads cannot exceed 64 bits");
        if (bits > bitsRemaining()) throw NqnxError("bit-packed read exceeds the payload boundary");
        std::uint64_t result = 0;
        for (unsigned i = 0; i < bits; ++i) {
            const std::size_t at = bitOffset_ + i;
            const auto bit = static_cast<std::uint64_t>((data_[at / 8] >> (at % 8)) & 1u);
            result |= bit << i;
        }
        bitOffset_ += bits;
        return result;
    }
private:
    const std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0, bitOffset_ = 0;
};

enum class NqnxSectionKind : std::uint16_t {
    Tide = 1,
    Anchor = 2,
    Weave = 3,
    DynamicPrecision = 4,
    User = 0x100
};

enum NqnxFlags : std::uint32_t {
    NqnxHasTide = 1u << 0,
    NqnxHasAnchor = 1u << 1,
    NqnxHasWeave = 1u << 2,
    NqnxHasDynamicPrecision = 1u << 3,
    NqnxBitPackedPayload = 1u << 4
};

struct NqnxSection {
    NqnxSectionKind kind = NqnxSectionKind::User;
    std::uint16_t flags = 0;
    std::uint32_t alignment = 8;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::uint64_t elementCount = 0;
};

struct NqnxHeader {
    static constexpr std::size_t encodedSize = 64;
    static constexpr std::size_t sectionEncodedSize = 32;
    static constexpr std::uint16_t version = 1;
    std::array<char, 4> magic{'N', 'Q', 'N', 'X'};
    std::uint16_t formatVersion = version;
    std::uint16_t headerSize = encodedSize;
    std::uint32_t flags = 0;
    std::uint16_t containerKind = 0;
    std::uint16_t abiVersion = 1;
    std::uint32_t schemaId = 0;
    std::uint32_t sectionCount = 0;
    std::uint64_t directoryOffset = encodedSize;
    std::uint64_t directoryBytes = 0;
    std::uint64_t payloadOffset = encodedSize;
    std::uint64_t payloadBytes = 0;
    std::uint64_t payloadHash = 0;

    void encode(std::vector<std::uint8_t>& output) const {
        output.assign(encodedSize, 0);
        std::copy(magic.begin(), magic.end(), reinterpret_cast<char*>(output.data()));
        put16(output, 4, formatVersion); put16(output, 6, headerSize);
        put32(output, 8, flags); put16(output, 12, containerKind); put16(output, 14, abiVersion);
        put32(output, 16, schemaId); put32(output, 20, sectionCount);
        put64(output, 24, directoryOffset); put64(output, 32, directoryBytes);
        put64(output, 40, payloadOffset); put64(output, 48, payloadBytes); put64(output, 56, payloadHash);
    }
    static NqnxHeader decode(const std::uint8_t* bytes, std::size_t size) {
        if (size < encodedSize) throw NqnxError("NQNX input is smaller than the fixed header");
        NqnxHeader result;
        std::copy(bytes, bytes + 4, result.magic.begin());
        if (result.magic != std::array<char, 4>{'N', 'Q', 'N', 'X'}) throw NqnxError("invalid NQNX magic");
        result.formatVersion = get16(bytes, 4); result.headerSize = get16(bytes, 6);
        result.flags = get32(bytes, 8); result.containerKind = get16(bytes, 12); result.abiVersion = get16(bytes, 14);
        result.schemaId = get32(bytes, 16); result.sectionCount = get32(bytes, 20);
        result.directoryOffset = get64(bytes, 24); result.directoryBytes = get64(bytes, 32);
        result.payloadOffset = get64(bytes, 40); result.payloadBytes = get64(bytes, 48); result.payloadHash = get64(bytes, 56);
        return result;
    }
    void validate(std::size_t totalBytes, const std::vector<NqnxSection>& sections) const {
        if (formatVersion == 0 || formatVersion > version) throw NqnxError("unsupported NQNX version");
        if (headerSize != encodedSize) throw NqnxError("NQNX header size is not canonical");
        if (sectionCount != sections.size()) throw NqnxError("NQNX section count does not match the directory");
        if (directoryOffset < headerSize || directoryBytes != sectionCount * sectionEncodedSize)
            throw NqnxError("invalid NQNX section directory bounds");
        if (directoryOffset > totalBytes || directoryBytes > totalBytes - directoryOffset)
            throw NqnxError("NQNX section directory exceeds the input");
        const std::uint64_t directoryEnd = directoryOffset + directoryBytes;
        if (payloadOffset < directoryEnd || payloadOffset > totalBytes || payloadBytes > totalBytes - payloadOffset)
            throw NqnxError("invalid NQNX payload bounds");
        if ((payloadOffset & 7u) != 0) throw NqnxError("NQNX payload is not 8-byte aligned");
        std::vector<std::pair<std::uint64_t, std::uint64_t>> ranges;
        for (const auto& section : sections) {
            if (section.alignment == 0 || (section.alignment & (section.alignment - 1)) != 0)
                throw NqnxError("NQNX section alignment must be a power of two");
            if (section.offset < payloadOffset || section.offset > totalBytes || section.size > totalBytes - section.offset)
                throw NqnxError("NQNX section exceeds the input");
            if (section.offset < payloadOffset + payloadBytes && section.offset + section.size > payloadOffset + payloadBytes)
                throw NqnxError("NQNX section exceeds the declared payload");
            if ((section.offset & (section.alignment - 1)) != 0) throw NqnxError("NQNX section is misaligned");
            ranges.emplace_back(section.offset, section.offset + section.size);
        }
        std::sort(ranges.begin(), ranges.end());
        for (std::size_t i = 1; i < ranges.size(); ++i)
            if (ranges[i].first < ranges[i - 1].second) throw NqnxError("NQNX sections overlap");
    }

private:
    static void put16(std::vector<std::uint8_t>& output, std::size_t offset, std::uint16_t value) {
        output[offset] = static_cast<std::uint8_t>(value); output[offset + 1] = static_cast<std::uint8_t>(value >> 8);
    }
    static void put32(std::vector<std::uint8_t>& output, std::size_t offset, std::uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) output[offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
    }
    static void put64(std::vector<std::uint8_t>& output, std::size_t offset, std::uint64_t value) {
        for (unsigned i = 0; i < 8; ++i) output[offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
    }
    static std::uint16_t get16(const std::uint8_t* input, std::size_t offset) {
        return static_cast<std::uint16_t>(input[offset]) | static_cast<std::uint16_t>(input[offset + 1]) << 8;
    }
    static std::uint32_t get32(const std::uint8_t* input, std::size_t offset) {
        std::uint32_t result = 0; for (unsigned i = 0; i < 4; ++i) result |= static_cast<std::uint32_t>(input[offset + i]) << (i * 8); return result;
    }
    static std::uint64_t get64(const std::uint8_t* input, std::size_t offset) {
        std::uint64_t result = 0; for (unsigned i = 0; i < 8; ++i) result |= static_cast<std::uint64_t>(input[offset + i]) << (i * 8); return result;
    }
};

class NqnxBuilder {
public:
    struct Input { NqnxSectionKind kind; std::uint16_t flags; std::uint32_t alignment; std::uint64_t elementCount; std::vector<std::uint8_t> bytes; };
    void add(NqnxSectionKind kind, std::vector<std::uint8_t> bytes, std::uint64_t elementCount = 0,
             std::uint16_t flags = 0, std::uint32_t alignment = 8) {
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) throw NqnxError("NQNX section alignment must be a power of two");
        inputs_.push_back({kind, flags, alignment, elementCount, std::move(bytes)});
    }
    std::vector<std::uint8_t> finish(std::uint32_t schemaId = 0, std::uint16_t containerKind = 0,
                                     std::uint16_t abiVersion = 1) const {
        NqnxHeader header;
        header.schemaId = schemaId; header.containerKind = containerKind; header.abiVersion = abiVersion;
        header.sectionCount = static_cast<std::uint32_t>(inputs_.size());
        header.directoryBytes = header.sectionCount * NqnxHeader::sectionEncodedSize;
        std::uint64_t cursor = align(header.directoryOffset + header.directoryBytes, 8);
        std::vector<NqnxSection> sections;
        sections.reserve(inputs_.size());
        for (const auto& input : inputs_) {
            cursor = align(cursor, input.alignment);
            sections.push_back({input.kind, input.flags, input.alignment, cursor,
                                static_cast<std::uint64_t>(input.bytes.size()), input.elementCount});
            cursor += input.bytes.size();
            switch (input.kind) {
                case NqnxSectionKind::Tide: header.flags |= NqnxHasTide; break;
                case NqnxSectionKind::Anchor: header.flags |= NqnxHasAnchor; break;
                case NqnxSectionKind::Weave: header.flags |= NqnxHasWeave; break;
                case NqnxSectionKind::DynamicPrecision: header.flags |= NqnxHasDynamicPrecision; break;
                default: break;
            }
        }
        header.payloadOffset = align(header.directoryOffset + header.directoryBytes, 8);
        header.payloadBytes = cursor - header.payloadOffset;
        std::vector<std::uint8_t> output(static_cast<std::size_t>(cursor), 0);
        for (std::size_t i = 0; i < sections.size(); ++i) {
            const auto& section = sections[i];
            const auto& input = inputs_[i];
            std::copy(input.bytes.begin(), input.bytes.end(), output.begin() + static_cast<std::size_t>(section.offset));
            writeSection(output, NqnxHeader::encodedSize + i * NqnxHeader::sectionEncodedSize, section);
        }
        header.payloadHash = hash(output.data() + header.payloadOffset, static_cast<std::size_t>(header.payloadBytes));
        std::vector<std::uint8_t> encodedHeader;
        header.encode(encodedHeader);
        std::copy(encodedHeader.begin(), encodedHeader.end(), output.begin());
        return output;
    }
private:
    static std::uint64_t align(std::uint64_t value, std::uint64_t alignment) {
        const auto remainder = value % alignment;
        return remainder == 0 ? value : value + alignment - remainder;
    }
    static std::uint64_t hash(const std::uint8_t* data, std::size_t size) {
        std::uint64_t result = 1469598103934665603ull;
        for (std::size_t i = 0; i < size; ++i) { result ^= data[i]; result *= 1099511628211ull; }
        return result;
    }
    static void put16(std::vector<std::uint8_t>& output, std::size_t offset, std::uint16_t value) {
        output[offset] = static_cast<std::uint8_t>(value); output[offset + 1] = static_cast<std::uint8_t>(value >> 8);
    }
    static void put32(std::vector<std::uint8_t>& output, std::size_t offset, std::uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) output[offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
    }
    static void put64(std::vector<std::uint8_t>& output, std::size_t offset, std::uint64_t value) {
        for (unsigned i = 0; i < 8; ++i) output[offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
    }
    static void writeSection(std::vector<std::uint8_t>& output, std::size_t offset, const NqnxSection& section) {
        put16(output, offset, static_cast<std::uint16_t>(section.kind)); put16(output, offset + 2, section.flags);
        put32(output, offset + 4, section.alignment); put64(output, offset + 8, section.offset);
        put64(output, offset + 16, section.size); put64(output, offset + 24, section.elementCount);
    }
    std::vector<Input> inputs_;
};

struct NqnxSlice { const std::uint8_t* data = nullptr; std::size_t size = 0; };

class NqnxReader {
public:
    explicit NqnxReader(const std::vector<std::uint8_t>& bytes) : bytes_(bytes) {
        header_ = NqnxHeader::decode(bytes_.data(), bytes_.size());
        if (header_.directoryBytes > bytes_.size() || header_.directoryOffset > bytes_.size() - header_.directoryBytes)
            throw NqnxError("NQNX directory exceeds the input");
        for (std::size_t i = 0; i < header_.sectionCount; ++i) sections_.push_back(readSection(header_.directoryOffset + i * NqnxHeader::sectionEncodedSize));
        header_.validate(bytes_.size(), sections_);
        if (header_.payloadHash != hash(bytes_.data() + header_.payloadOffset, static_cast<std::size_t>(header_.payloadBytes)))
            throw NqnxError("NQNX payload hash mismatch");
    }
    const NqnxHeader& header() const noexcept { return header_; }
    const std::vector<NqnxSection>& sections() const noexcept { return sections_; }
    NqnxSlice section(NqnxSectionKind kind) const noexcept {
        for (const auto& item : sections_) if (item.kind == kind)
            return {bytes_.data() + item.offset, static_cast<std::size_t>(item.size)};
        return {};
    }
    BitPackedReader bitPacked(NqnxSectionKind kind) const {
        const auto view = section(kind);
        if (!view.data) throw NqnxError("requested NQNX section is absent");
        return BitPackedReader(view.data, view.size);
    }
private:
    static std::uint16_t get16(const std::uint8_t* input, std::size_t offset) { return static_cast<std::uint16_t>(input[offset]) | static_cast<std::uint16_t>(input[offset + 1]) << 8; }
    static std::uint32_t get32(const std::uint8_t* input, std::size_t offset) { std::uint32_t result = 0; for (unsigned i = 0; i < 4; ++i) result |= static_cast<std::uint32_t>(input[offset + i]) << (i * 8); return result; }
    static std::uint64_t get64(const std::uint8_t* input, std::size_t offset) { std::uint64_t result = 0; for (unsigned i = 0; i < 8; ++i) result |= static_cast<std::uint64_t>(input[offset + i]) << (i * 8); return result; }
    NqnxSection readSection(std::uint64_t offset) const {
        const auto at = static_cast<std::size_t>(offset);
        if (at > bytes_.size() || NqnxHeader::sectionEncodedSize > bytes_.size() - at) throw NqnxError("NQNX section directory entry exceeds the input");
        return {static_cast<NqnxSectionKind>(get16(bytes_.data(), at)), get16(bytes_.data(), at + 2), get32(bytes_.data(), at + 4), get64(bytes_.data(), at + 8), get64(bytes_.data(), at + 16), get64(bytes_.data(), at + 24)};
    }
    static std::uint64_t hash(const std::uint8_t* data, std::size_t size) { std::uint64_t result = 1469598103934665603ull; for (std::size_t i = 0; i < size; ++i) { result ^= data[i]; result *= 1099511628211ull; } return result; }
    const std::vector<std::uint8_t>& bytes_;
    NqnxHeader header_;
    std::vector<NqnxSection> sections_;
};

} // namespace noe
