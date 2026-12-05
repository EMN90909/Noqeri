#pragma once
#include "diagnostics.hpp"
#include <filesystem>
#include <string>

namespace noe {
enum class FormatStyle { Preserve, Compact, Readable };
class Formatter { public: std::string format(const std::string& source,Diagnostics& diagnostics) const; std::string format(const std::string& source,Diagnostics& diagnostics,FormatStyle style) const; };
class TestRunner { public: int runDirectory(const std::filesystem::path& dir,bool checked=false) const; };
class LanguageServer { public: int run(); };
int runProductionDoctor(const std::filesystem::path& root);
int runSecurityAudit(const std::filesystem::path& root);
} // namespace noe
