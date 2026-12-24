#pragma once
#include "ast.hpp"
#include "diagnostics.hpp"
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace noe {
using ModuleId = std::uint32_t;
struct SourceFile { SourceId id=0; std::filesystem::path path; std::string text; };
struct ModuleUnit { ModuleId id=0; SourceId source=0; std::filesystem::path path; std::string declaredName; Program ast; std::vector<ModuleId> imports; };
struct StashLockPin { std::string version; std::string sha256Hex; };
class ModuleGraph {
public:
    bool load(const std::filesystem::path& root,Diagnostics& diagnostics);
    bool loadWithOverlay(const std::filesystem::path& root,const std::filesystem::path& overlayPath,std::string overlayText,Diagnostics& diagnostics);
    bool loadStashBuffer(const std::string& logicalName,const std::string& archiveBytes,Diagnostics& diagnostics);
    void addStashOverlayBuffer(const std::filesystem::path& logicalArchivePath,std::string archiveBytes);
    void clearStashOverlays();
    const std::vector<ModuleUnit>& modules() const { return modules_; }
    const std::vector<SourceFile>& sources() const { return sources_; }
    const std::unordered_map<std::string,std::string>& loadedStashDigests() const { return loadedStashDigests_; }
    Program mergedProgram() const;
    void setParseJobs(std::size_t jobs) { parseJobs_=jobs; }
    std::size_t parallelParsed() const { return parallelParsed_; }
    std::size_t parseCacheHits() const { return parseHits_; }
    std::size_t parseCacheMisses() const { return parseMisses_; }
private:
    void resetGraphState(const std::filesystem::path& rootHint);
    std::filesystem::path resolveStashArchiveCandidate(const std::string& spec,const std::string& requiredVersion,const std::filesystem::path& fromDir) const;
    bool loadOne(const std::filesystem::path& path,Diagnostics& diagnostics,ModuleId* out);
    void prefetchLocalImports(const std::filesystem::path& parent,const Program& ast);
    std::size_t parseJobs_=1,parseHits_=0,parseMisses_=0,parallelParsed_=0;
    std::vector<ModuleUnit> modules_;
    std::vector<SourceFile> sources_;
    std::unordered_map<std::string,ModuleId> byCanonicalPath_;
    std::unordered_map<std::string,std::string> overlays_;
    std::unordered_map<std::string,std::string> stashBuffers_;
    std::unordered_map<std::string,std::filesystem::path> stashLoadedArchives_;
    std::unordered_map<std::string,std::filesystem::path> stashPackageEntries_;
    std::unordered_map<std::string,StashLockPin> lockPins_;
    std::unordered_map<std::string,std::string> loadedStashVersions_;
    std::unordered_map<std::string,std::string> loadedStashDigests_;
    std::unordered_set<std::string> loadingStashArchives_;
    std::unordered_set<std::string> loadingModules_;
    std::vector<std::filesystem::path> stashSearchRoots_;
    mutable std::unordered_map<std::string,std::string> canonicalPathCache_;
    std::unordered_map<std::string,std::filesystem::path> standardPathCache_;
};
} // namespace noe
