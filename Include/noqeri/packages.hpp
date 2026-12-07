#pragma once
#include "diagnostics.hpp"
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace noe {

enum class DependencySource { Registry, Git, Path };
struct DependencySpec { std::string package; std::string version; DependencySource source=DependencySource::Registry; std::string location; std::string checksum; };
struct SchemaField { std::string name; std::string type; };
struct NativeConfig { std::vector<std::string> sources; std::vector<std::string> include; std::vector<std::string> libs; std::vector<std::string> libDirs; };
struct ProjectManifest { std::string name="app",version="0.0.0",edition="2026",entry="src/main.noqeri",profile="app",target="x86_64-unknown-none",registry="https://api-nodules.onrender.com"; std::unordered_map<std::string,std::string> dependencies; std::unordered_map<std::string,DependencySpec> dependencySpecs; NativeConfig native; };
class PackageManager { public: std::optional<ProjectManifest> loadManifest(const std::filesystem::path&path,Diagnostics&diagnostics)const; bool writeLock(const ProjectManifest&manifest,const std::filesystem::path&path,Diagnostics&diagnostics)const; bool createProject(const std::filesystem::path&directory,const std::string&name,Diagnostics&diagnostics)const; bool createWebProject(const std::filesystem::path&directory,const std::string&name,Diagnostics&diagnostics)const; bool generateWebArtifact(const std::filesystem::path&directory,const std::string&kind,const std::string&name,const std::vector<SchemaField>&fields,Diagnostics&diagnostics)const; };

} // namespace noe
