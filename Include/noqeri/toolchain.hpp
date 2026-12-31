#pragma once
#include "compiler.hpp"
#include "runtime.hpp"
#include "thread_traits.hpp"
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace noe {

enum class Isa { Generic, SSE2, SSE42, AVX2, AVX512, AVX10, NEON, SVE, SVE2, RVV, CUDA };
const char* isaName(Isa isa);
std::optional<Isa> parseIsa(const std::string& name);
// Returns true only when the current host can execute the selected CPU
// profile. Cross-target callers may explicitly opt into an unverified
// profile with NOQERI_ASSUME_ISA=1; ordinary AOT builds fail closed.
bool hostSupportsIsa(Isa isa);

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
    bool release=false;
    bool freestanding=false;
    bool visibilityHidden=false;
    bool skipValidation=false;
    std::filesystem::path linkerScript;
    std::filesystem::path mapFile;
    std::vector<std::filesystem::path> embeddedAssets;
    std::vector<std::filesystem::path> extraLinkInputs;
    std::vector<std::string> extraLinkFlags;
    bool timePasses=false;
    std::filesystem::path sourcePath;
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
    class Scope {
    public:
        Scope()=default;
        Scope(LeashArena& arena,std::size_t checkpoint):arena_(&arena),checkpoint_(checkpoint){}
        Scope(const Scope&)=delete;
        Scope& operator=(const Scope&)=delete;
        Scope(Scope&& other) noexcept:arena_(other.arena_),checkpoint_(other.checkpoint_){other.arena_=nullptr;}
        Scope& operator=(Scope&& other) noexcept {
            if(this!=&other){close();arena_=other.arena_;checkpoint_=other.checkpoint_;other.arena_=nullptr;}
            return *this;
        }
        ~Scope(){close();}
        void close() noexcept;
    private:
        LeashArena* arena_=nullptr;
        std::size_t checkpoint_=0;
    };
    void allocate(std::size_t bytes);
    std::size_t checkpoint() const { return liveBytes_; }
    void releaseTo(std::size_t checkpoint) noexcept;
    void releaseScope();
    Scope scope() { return Scope(*this,checkpoint()); }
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
class EtchSpecializer {
public:
    // Specialize the already-monomorphized NIR for one fixed ISA. Calls are
    // rewritten to the selected symbols, so no runtime ISA dispatch remains.
    bool specialize(NirProgram& program, Isa isa, std::vector<EtchInstance>* instances,
                    Diagnostics& diagnostics) const;
};
class SendSyncChecker {
public:
    // Structural eligibility; raw thread ABI calls are guarded by SafetyAnnotator.
    ThreadTraits infer(const Program& program,const Type& type) const;
    bool check(const Program& program, Diagnostics& diagnostics, bool allowUnsafe=false) const;
};
class CheckedIrEvaluator {
public:
    bool validate(const NirProgram& program, Diagnostics& diagnostics, std::size_t* instructionCount=nullptr, std::size_t jobs=0) const;
};

// Verifies the ownership facts that survive lowering. Stack-backed pointers
// are allowed inside a function, but may never be returned as an owned value.
// This is deliberately a small, backend-independent proof layer: every AOT
// backend and the interpreter consume the same checked NIR contract.
class LeashVerifier {
public:
    bool validate(const NirProgram& program, Diagnostics& diagnostics, std::size_t jobs=0) const;
};

class UnifiedAotBackend {
public:
    bool emit(const NirProgram& program, const std::filesystem::path& output,
              const ToolchainOptions& options, Diagnostics& diagnostics) const;
};
// Append Loom's generated asset data and lookup ABI to portable C source.
bool appendEmbeddedAssets(const std::filesystem::path& source,
                          const std::vector<std::filesystem::path>& assets,Diagnostics& diagnostics);
class LoomLinker {
public:
    bool link(const std::vector<std::filesystem::path>& objects,
              const std::filesystem::path& output, bool staticLink,
              Diagnostics& diagnostics, bool thinLto=false,
              const std::filesystem::path& thinLtoCacheDir={},
              bool preserveEntrypoint=false,bool preserveAssets=false,
              bool freestanding=false,const std::filesystem::path& linkerScript={},
              const std::filesystem::path& mapFile={},
              const std::vector<std::string>& extraFlags={}) const;
};

} // namespace noe
