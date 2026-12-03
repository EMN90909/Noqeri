#pragma once

#include "diagnostics.hpp"
#include "types.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace noe::compute {
enum class Precision { F64, F32, F16, BF16, F8E4M3, F8E5M2, I64, I32, I16, I8, I4 };
const char* precisionName(Precision precision);
std::size_t storageBytes(Precision precision);
bool isFloating(Precision precision);
bool isSigned(Precision precision);
double roundToPrecision(double value, Precision precision);
std::uint8_t packInt4(std::int8_t value);
std::int8_t unpackInt4(std::uint8_t packed, bool highNibble);

enum class Device { CPU, NVIDIA, AMD, Vulkan, OpenCL, Metal, WebGPU };
enum class ComputeOp { Input, Constant, Convert, Add, Multiply, Fma, VectorLoad,
                       VectorStore, ReduceAdd, ParallelFor, Barrier };
struct HardwareCapabilities {
    bool sse42=false, avx2=false, avx512f=false, fma=false, f16c=false;
    bool bf16=false, neon=false, sve=false, opencl=false;
    std::string architecture;
    std::string description;
};
HardwareCapabilities detectHardware();
struct ComputeValue { std::uint32_t id=0; Precision precision=Precision::F32; std::vector<std::size_t> shape; };
struct ComputeInstruction {
    ComputeOp op=ComputeOp::Input; std::uint32_t result=0;
    std::vector<std::uint32_t> operands; Precision precision=Precision::F32;
    std::vector<std::size_t> shape; double constant=0.0; std::size_t axis=0;
};
struct ComputeKernel {
    std::string name; Device device=Device::CPU; std::vector<ComputeValue> values;
    std::vector<ComputeInstruction> instructions; std::size_t workgroupSize=1;
};
class Validator { public: bool validate(const ComputeKernel& kernel, std::string& error) const; };
} // namespace noe::compute
