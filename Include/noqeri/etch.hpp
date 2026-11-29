// SPDX-License-Identifier: MIT OR Apache-2.0
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

namespace noqeri::etch {

struct Key {
    std::string generic;
    std::string typeArguments;
    std::string isa;
    std::uint64_t bodyHash = 0;
    bool operator==(const Key &other) const {
        return bodyHash == other.bodyHash && generic == other.generic &&
               typeArguments == other.typeArguments && isa == other.isa;
    }
};

struct KeyHash {
    std::size_t operator()(const Key &key) const noexcept {
        std::size_t h = std::hash<std::string>{}(key.generic);
        h ^= std::hash<std::string>{}(key.typeArguments) + 0x9e3779b9u + (h << 6) + (h >> 2);
        h ^= std::hash<std::string>{}(key.isa) + 0x9e3779b9u + (h << 6) + (h >> 2);
        h ^= std::hash<std::uint64_t>{}(key.bodyHash) + 0x9e3779b9u + (h << 6) + (h >> 2);
        return h;
    }
};

class Cache {
public:
    explicit Cache(std::size_t depthLimit = 64) : depthLimit_(depthLimit) {}

    std::string intern(const Key &key, std::size_t depth = 0) {
        if (depth > depthLimit_) return {};
        auto found = instances_.find(key);
        if (found != instances_.end()) return found->second;
        const auto id = instances_.size();
        const auto symbol = key.generic + "__etch_" + std::to_string(id);
        instances_.emplace(key, symbol);
        return symbol;
    }

    std::size_t size() const noexcept { return instances_.size(); }
    std::size_t depthLimit() const noexcept { return depthLimit_; }

private:
    std::size_t depthLimit_;
    std::unordered_map<Key, std::string, KeyHash> instances_;
};

} // namespace noqeri::etch
