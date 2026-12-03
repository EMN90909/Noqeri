#pragma once
#include "compute.hpp"
#include <string>
namespace noe::spark {
enum class Target { WGSL, SPIRV, PTX, AMDGPU, Metal };
class Backend { public: bool emit(const compute::ComputeKernel&,Target,std::string&,std::string&) const; };
} // namespace noe::spark
