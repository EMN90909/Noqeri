#include "noqeri/compute.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#if defined(__x86_64__) || defined(_M_X64)
#include <cpuid.h>
#endif

namespace noe::compute {
const char* precisionName(Precision p) { switch(p) {
    case Precision::F64:return "f64"; case Precision::F32:return "f32"; case Precision::F16:return "f16";
    case Precision::BF16:return "bf16"; case Precision::F8E4M3:return "f8e4m3"; case Precision::F8E5M2:return "f8e5m2";
    case Precision::I64:return "i64"; case Precision::I32:return "i32"; case Precision::I16:return "i16";
    case Precision::I8:return "i8"; case Precision::I4:return "i4"; } return "unknown"; }
std::size_t storageBytes(Precision p) { return p==Precision::I4||p==Precision::I8||p==Precision::F8E4M3||p==Precision::F8E5M2?1:p==Precision::F16||p==Precision::BF16||p==Precision::I16?2:p==Precision::F32||p==Precision::I32?4:8; }
bool isFloating(Precision p) { return p==Precision::F64||p==Precision::F32||p==Precision::F16||p==Precision::BF16||p==Precision::F8E4M3||p==Precision::F8E5M2; }
bool isSigned(Precision p) { return p!=Precision::I4&&p!=Precision::I8&&p!=Precision::I16&&p!=Precision::I32&&p!=Precision::I64; }
double roundToPrecision(double value, Precision p) {
    if(!std::isfinite(value)||p==Precision::F64)return value;
    if(p==Precision::F32)return static_cast<float>(value);
    if(p==Precision::F16||p==Precision::BF16){ float f=static_cast<float>(value); std::uint32_t bits=0; std::memcpy(&bits,&f,4); const unsigned shift=p==Precision::BF16?16:13; const auto mask=(1u<<shift)-1u, half=1u<<(shift-1); const auto low=bits&mask; if(low>half||(low==half&&((bits>>shift)&1u)))bits+=1u<<shift; if(p==Precision::BF16){bits&=0xffff0000u;std::memcpy(&f,&bits,4);return f;} const auto sign=bits&0x80000000u; const int exp=int((bits>>23)&255)-127; if(exp>15)return sign?-65504.0:65504.0; if(exp<-14)return sign?-0.0:0.0; const auto h=(sign?0x8000u:0u)|std::uint32_t((exp+15)<<10)|((bits&0x7fffffu)>>13); const auto rebits=((h&0x8000u)<<16)|(((h>>10)&31u)+112u)<<23|(h&1023u)<<13; std::memcpy(&f,&rebits,4);return f; }
    if(p==Precision::F8E4M3||p==Precision::F8E5M2){const double step=p==Precision::F8E4M3?std::ldexp(1.0,-3):std::ldexp(1.0,-2);return std::round(value/step)*step;}
    const double scale=p==Precision::I4?7.0:p==Precision::I8?127.0:p==Precision::I16?32767.0:p==Precision::I32?2147483647.0:9223372036854775807.0; return std::round(std::max(-1.0,std::min(1.0,value))*scale)/scale;
}
std::uint8_t packInt4(std::int8_t value){int v=std::max(-8,std::min(7,int(value)));return static_cast<std::uint8_t>(v<0?v+16:v);}
std::int8_t unpackInt4(std::uint8_t packed,bool high){int v=(packed>>(high?4:0))&15;return static_cast<std::int8_t>(v&8?v-16:v);}
HardwareCapabilities detectHardware(){
    HardwareCapabilities h;
#if defined(__x86_64__) || defined(_M_X64)
    h.architecture="x86_64"; unsigned a=0,b=0,c=0,d=0;
    if(__get_cpuid(1,&a,&b,&c,&d)){h.sse42=c&(1u<<20);h.fma=c&(1u<<12);h.f16c=c&(1u<<29);}
    if(__get_cpuid_count(7,0,&a,&b,&c,&d)){h.avx2=b&(1u<<5);h.avx512f=b&(1u<<16);}
#elif defined(__aarch64__) || defined(__arm__)
    h.architecture=sizeof(void*)==8?"aarch64":"arm";
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    h.neon=true;
#endif
#if defined(__ARM_FEATURE_SVE)
    h.sve=true;
#endif
#else
    h.architecture="unknown";
#endif
    h.description=std::string("arch=")+h.architecture+";avx2="+(h.avx2?"1":"0")+";avx512f="+(h.avx512f?"1":"0")+";neon="+(h.neon?"1":"0");
    return h;
}
bool Validator::validate(const ComputeKernel& k,std::string& error) const {
    if(k.name.empty()){error="compute kernel has no name";return false;} if(!k.workgroupSize||k.workgroupSize>1024){error="compute workgroup size is outside 1..1024";return false;}
    std::unordered_map<std::uint32_t,ComputeValue> values; for(const auto& v:k.values){if(!v.id||values.count(v.id)){error="duplicate or zero compute value id";return false;}values.emplace(v.id,v);}
    for(const auto& i:k.instructions){if(!i.result){error="compute instruction has no result id";return false;}for(auto operand:i.operands)if(!values.count(operand)){error="compute instruction references an unknown value";return false;}if((i.op==ComputeOp::Add||i.op==ComputeOp::Multiply||i.op==ComputeOp::Fma)&&i.operands.size()!=(i.op==ComputeOp::Fma?3u:2u)){error="arithmetic instruction has the wrong arity";return false;}if(i.op==ComputeOp::Convert&&i.operands.size()!=1){error="convert instruction has the wrong arity";return false;}}
    return true;
}
} // namespace noe::compute
