#pragma once
#include "compiler.hpp"
#include "runtime.hpp"
#include "thread_traits.hpp"
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace noe {

enum class Isa { Generic, SSE42, AVX2, AVX512, NEON, CUDA };
const char* isaName(Isa isa);
std::optional<Isa> parseIsa(const std::string& name);

struct EtchInstance {
    std::string function;
    std::string typeArguments;
    Isa isa=Isa::Generic;
    std::string symbol;
};
struct ToolchainOptions {
    Isa isa=Isa::Generic;
    OptimizationLevel optimization=OptimizationLevel::O1;
    bool thinLto=false;
    bool staticLink=false;
    bool emitLlvmIr=false;
    bool directLlvm=false;
};
struct ToolchainReport {
    std::vector<EtchInstance> etch;
    std::size_t arenaAllocations=0;
    std::size_t arenaReleases=0;
    std::size_t checkedInstructions=0;
    bool sendSyncVerified=false;
};

// Leash is a deterministic scope/arena ledger used by the compiler and runtime
// bridge. It never retains pointers and therefore cannot become a GC substitute.
class LeashArena {
public:
    explicit LeashArena(std::size_t capacity=0):capacity_(capacity){}
    void allocate(std::size_t bytes);
    void releaseScope();
    std::size_t liveBytes() const { return liveBytes_; }
    std::size_t allocations() const { return allocations_; }
    std::size_t releases() const { return releases_; }
private:
    std::size_t capacity_=0, liveBytes_=0, allocations_=0, releases_=0;
};

class AliasMutabilityChecker {
public:
    bool check(const Program& program, Diagnostics& diagnostics) const;
};
class SendSyncChecker {
public:
    // Structural eligibility; raw thread ABI calls are guarded by SafetyAnnotator.
    ThreadTraits infer(const Program& program,const Type& type) const;
    bool check(const Program& program, Diagnostics& diagnostics, bool allowUnsafe=true) const;
};
class CheckedIrEvaluator {
public:
    bool validate(const NirProgram& program, Diagnostics& diagnostics, std::size_t* instructionCount=nullptr) const;
};

class UnifiedAotBackend {
public:
    bool emit(const NirProgram& program, const std::filesystem::path& output,
              const ToolchainOptions& options, Diagnostics& diagnostics) const;
};
class LoomLinker {
public:
    bool link(const std::vector<std::filesystem::path>& objects,
              const std::filesystem::path& output, bool staticLink,
              Diagnostics& diagnostics) const;
};

} // namespace noe
