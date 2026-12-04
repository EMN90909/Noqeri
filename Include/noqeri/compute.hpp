#pragma once

#include "diagnostics.hpp"
#include "types.hpp"
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>
#include <unordered_map>

namespace noe::compute {
enum class Precision { F64, F32, F16, BF16, F8E4M3, F8E5M2, I64, I32, I16, I8, I4 };
const char* precisionName(Precision precision);
std::size_t storageBytes(Precision precision);
bool isFloating(Precision precision);
bool isSigned(Precision precision);
double roundToPrecision(double value, Precision precision);
std::uint8_t packInt4(std::int8_t value);
std::int8_t unpackInt4(std::uint8_t packed, bool highNibble);
std::uint16_t encodeF16(double value);
double decodeF16(std::uint16_t bits);
std::uint16_t encodeBF16(double value);
double decodeBF16(std::uint16_t bits);
std::uint8_t encodeFP8(double value, Precision format);
double decodeFP8(std::uint8_t bits, Precision format);
std::int64_t convertInteger(double value, Precision format);
double quantizeNormalized(double value, Precision format);

class PackedInt4 {
public:
    explicit PackedInt4(std::size_t count=0):count_(count),bytes_(count/2+count%2,0){}
    std::size_t size() const { return count_; }
    std::int8_t get(std::size_t index) const;
    void set(std::size_t index, std::int8_t value);
    const std::vector<std::uint8_t>& bytes() const { return bytes_; }
private:
    std::size_t count_=0;
    std::vector<std::uint8_t> bytes_;
};
struct QuantizedInt4 { PackedInt4 data; double scale=1.0; std::int8_t zeroPoint=0; };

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
bool elementCount(const std::vector<std::size_t>& shape, std::size_t& count);
class Validator { public: bool validate(const ComputeKernel& kernel, std::string& error) const; };
// Reference CPU execution for validated floating-point kernels. Host buffers
// are row-major, owned by the caller; results are committed only on success.
// Integer kernels require a separate exact-integer storage contract.
using HostTensor = std::vector<double>;
using HostInputs = std::unordered_map<std::uint32_t, HostTensor>;
class CpuExecutor {
public:
    bool execute(const ComputeKernel&,const HostInputs&,HostTensor&,std::string&) const;
};
} // namespace noe::compute
