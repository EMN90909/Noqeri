#pragma once

#include "diagnostics.hpp"
#include "nir.hpp"
#include <filesystem>
#include <string>

namespace noe {

// Direct, deliberately closed NIR -> WebAssembly emitter.  It accepts the
// scalar, side-effect-free subset that can be represented without a host ABI:
// integer/boolean/float values, locals, arithmetic, comparisons, calls and
// straight-line returns.  Unsupported NIR is rejected with a diagnostic; it
// is never silently lowered to a different meaning.
class WasmBackend {
public:
    std::string emitModule(const NirProgram& program, Diagnostics& diagnostics) const;
    bool emitModule(const NirProgram& program, const std::filesystem::path& output,
                    Diagnostics& diagnostics) const;
};

} // namespace noe
