#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace noqeri_stash {

struct StashDependency {
    std::string name;
    std::string version;
    std::string sha256Hex;
};

struct StashManifest {
    std::string name;
    std::string version;
    std::string languageVersion = "0.1.6";
    std::uint32_t abiVersion = 2;
    std::string entry;
    std::vector<std::string> exports;
    std::vector<StashDependency> dependencies;
};

struct StashEntry {
    std::string path;
    std::string data;
    std::uint32_t adler32 = 0;
    std::string sha256Hex;
};

struct StashArchive {
    StashManifest manifest;
    std::vector<StashEntry> entries;
    std::string archiveSha256Hex;
    const StashEntry* findEntry(std::string_view path) const;
};

std::string buildStashArchive(const StashManifest& manifest,
                            const std::vector<std::pair<std::string, std::string>>& files);
bool loadStashArchiveFromBytes(std::string_view bytes, StashArchive& out, std::string& error);
bool loadStashArchiveFromFile(const std::filesystem::path& path, StashArchive& out, std::string& error);

} // namespace noqeri_stash
