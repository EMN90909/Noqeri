#include "noqeri/compute.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include "noqeri/compute_features.hpp"
namespace noe::compute {
namespace {
// Round a nonnegative, bounded significand to nearest, ties to even.
unsigned nearestEven(double x) {
    const double f = std::floor(x);
    const auto q = static_cast<unsigned>(f);
    const double r = x - f;
    return q + (r > 0.5 || (r == 0.5 && (q & 1u)));
}
// Encode directly from binary64: no intermediate binary32 double rounding.
// Finite overflow saturates; infinities are preserved where representable.
unsigned encodeBinary(double v, int eb, int mb, int bias, bool finiteOnly) {
    const unsigned sign = std::signbit(v) ? 1u << (eb + mb) : 0u;
    const unsigned allExp = (1u << eb) - 1;
    const unsigned unit = 1u << mb;
    const unsigned maxCode = finiteOnly ? (allExp << mb) | (unit - 2) :
                                         ((allExp - 1) << mb) | (unit - 1);
    if (std::isnan(v)) return sign | (allExp << mb) | (finiteOnly ? unit - 1 : unit / 2);
    if (std::isinf(v)) return sign | (finiteOnly ? maxCode : allExp << mb);
    const double a = std::fabs(v);
    if (a == 0) return sign;
    int exponent = 0;
    const double fraction = std::frexp(a, &exponent);
    const int field = exponent - 1 + bias;
    if (field <= 0) {
        return sign | nearestEven(std::ldexp(a, bias + mb - 1));
    }
    if (field > static_cast<int>(allExp)) return sign | maxCode;
    const unsigned mantissa = nearestEven(std::ldexp(fraction, mb + 1));
    const unsigned code = (static_cast<unsigned>(field) << mb) + mantissa - unit;
    return sign | std::min(code, maxCode);
}
double decodeBinary(unsigned code, int eb, int mb, int bias, bool finiteOnly) {
    const unsigned allExp = (1u << eb) - 1;
    const unsigned unit = 1u << mb;
    const unsigned exponent = (code >> mb) & allExp;
    const unsigned mantissa = code & (unit - 1);
    const bool negative = (code & (1u << (eb + mb))) != 0;
    double v;
    if (exponent == allExp && (finiteOnly ? mantissa == unit - 1 : mantissa != 0))
        v = std::numeric_limits<double>::quiet_NaN();
    else if (exponent == allExp && !finiteOnly)
        v = std::numeric_limits<double>::infinity();
    else if (exponent == 0)
        v = std::ldexp(static_cast<double>(mantissa), 1 - bias - mb);
    else
        v = std::ldexp(static_cast<double>(unit + mantissa), static_cast<int>(exponent) - bias - mb);
    return negative ? -v : v;
}
bool validPrecision(Precision p) {
    return p >= Precision::F64 && p <= Precision::I4;
}
}
const char* precisionName(Precision p){switch(p){case Precision::F64:return"f64";case Precision::F32:return"f32";case Precision::F16:return"f16";case Precision::BF16:return"bf16";case Precision::F8E4M3:return"f8e4m3";case Precision::F8E5M2:return"f8e5m2";case Precision::I64:return"i64";case Precision::I32:return"i32";case Precision::I16:return"i16";case Precision::I8:return"i8";case Precision::I4:return"i4";}return"unknown";}
std::size_t storageBytes(Precision p){return p==Precision::I4||p==Precision::I8||p==Precision::F8E4M3||p==Precision::F8E5M2?1:p==Precision::F16||p==Precision::BF16||p==Precision::I16?2:p==Precision::F32||p==Precision::I32?4:8;}
bool isFloating(Precision p){return p<=Precision::F8E5M2;} bool isSigned(Precision p){return isFloating(p)||p>=Precision::I64;}
std::uint16_t encodeF16(double v){return static_cast<std::uint16_t>(encodeBinary(v,5,10,15,false));}
double decodeF16(std::uint16_t v){return decodeBinary(v,5,10,15,false);}
std::uint16_t encodeBF16(double v){return static_cast<std::uint16_t>(encodeBinary(v,8,7,127,false));}
double decodeBF16(std::uint16_t v){return decodeBinary(v,8,7,127,false);}
std::uint8_t encodeFP8(double v,Precision p){
    if(p==Precision::F8E4M3)return static_cast<std::uint8_t>(encodeBinary(v,4,3,7,true));
    if(p==Precision::F8E5M2)return static_cast<std::uint8_t>(encodeBinary(v,5,2,15,false));
    throw std::invalid_argument("expected FP8 precision");
}
double decodeFP8(std::uint8_t v,Precision p){
    if(p==Precision::F8E4M3)return decodeBinary(v,4,3,7,true);
    if(p==Precision::F8E5M2)return decodeBinary(v,5,2,15,false);
    throw std::invalid_argument("expected FP8 precision");
}
std::int64_t convertInteger(double v,Precision p){
    int bits;
    switch(p){case Precision::I4:bits=4;break;case Precision::I8:bits=8;break;
        case Precision::I16:bits=16;break;case Precision::I32:bits=32;break;
        case Precision::I64:bits=64;break;default:throw std::invalid_argument("expected integer precision");}
    const auto lo=bits==64?std::numeric_limits<std::int64_t>::min():-(std::int64_t{1}<<(bits-1));
    const auto hi=bits==64?std::numeric_limits<std::int64_t>::max():(std::int64_t{1}<<(bits-1))-1;
    if(std::isnan(v))return 0;
    const double rounded=std::round(v);
    const double upper=std::ldexp(1.0,bits-1);
    if(rounded>=upper)return hi;
    if(rounded<=-upper)return lo;
    return static_cast<std::int64_t>(rounded);
}
double quantizeNormalized(double v,Precision p){double scale=p==Precision::I4?7:p==Precision::I8?127:p==Precision::I16?32767:p==Precision::I32?2147483647:1;return std::round(std::max(-1.0,std::min(1.0,v))*scale)/scale;}
double roundToPrecision(double v,Precision p){if(p==Precision::F64)return v;if(p==Precision::F32)return float(v);if(p==Precision::F16)return decodeF16(encodeF16(v));if(p==Precision::BF16)return decodeBF16(encodeBF16(v));if(p==Precision::F8E4M3||p==Precision::F8E5M2)return decodeFP8(encodeFP8(v,p),p);return double(convertInteger(v,p));}
std::uint8_t packInt4(std::int8_t v){int x=std::max(-8,std::min(7,int(v)));return std::uint8_t(x<0?x+16:x);} std::int8_t unpackInt4(std::uint8_t b,bool high){int x=(b>>(high?4:0))&15;return std::int8_t((x&8)?x-16:x);}
std::int8_t PackedInt4::get(std::size_t i)const{if(i>=count_)throw std::out_of_range("packed int4 index");return unpackInt4(bytes_[i/2],i&1);} void PackedInt4::set(std::size_t i,std::int8_t v){if(i>=count_)throw std::out_of_range("packed int4 index");auto n=packInt4(v);if(i&1)bytes_[i/2]=std::uint8_t((bytes_[i/2]&15)|(n<<4));else bytes_[i/2]=std::uint8_t((bytes_[i/2]&240)|n);}
HardwareCapabilities detectHardware(){
    HardwareCapabilities h;
    const auto m=detail::cpuFeatures();
    h.sse42=(m&NQ_COMPUTE_SSE42)!=0;h.avx2=(m&NQ_COMPUTE_AVX2)!=0;
    h.avx512f=(m&NQ_COMPUTE_AVX512F)!=0;h.fma=(m&NQ_COMPUTE_FMA)!=0;
    h.f16c=(m&NQ_COMPUTE_F16C)!=0;h.neon=(m&NQ_COMPUTE_NEON)!=0;
    h.sve=(m&NQ_COMPUTE_SVE)!=0;
#if defined(_M_X64)||defined(__x86_64__)
    h.architecture="x86_64";
#elif defined(_M_IX86)||defined(__i386__)
    h.architecture="x86";
#elif defined(_M_ARM64)||defined(__aarch64__)
    h.architecture="aarch64";
#elif defined(_M_ARM)||defined(__arm__)
    h.architecture="arm";
#else
    h.architecture="unknown";
#endif
    h.description=std::string("arch=")+h.architecture;return h;
}
bool elementCount(const std::vector<std::size_t>& shape,std::size_t& count){
    if(shape.empty())return false;
    count=1;
    for(auto d:shape){
        if(!d||count>std::numeric_limits<std::size_t>::max()/d)return false;
        count*=d;
    }
    return true;
}
bool Validator::validate(const ComputeKernel& k,std::string& e)const{
    e.clear();
    auto reject=[&](const char* msg){e=msg;return false;};
    if(k.name.empty())return reject("compute kernel has no name");
    if(!k.workgroupSize||k.workgroupSize>1024)return reject("compute workgroup size is outside 1..1024");
    auto validValue=[](Precision p,const std::vector<std::size_t>& shape){
        std::size_t n=0;
        return validPrecision(p)&&elementCount(shape,n)&&
            (p==Precision::I4||n<=std::numeric_limits<std::size_t>::max()/storageBytes(p));
    };
    std::unordered_map<std::uint32_t,ComputeValue> v;
    for(const auto& x:k.values){
        if(!x.id||!v.emplace(x.id,x).second)return reject("duplicate or zero compute value id");
        if(!validValue(x.precision,x.shape))return reject("invalid compute value precision or shape");
    }
    for(const auto& i:k.instructions){
        if(!i.result||v.count(i.result))return reject("duplicate or zero compute instruction result id");
        if(!validValue(i.precision,i.shape))return reject("invalid compute instruction precision or shape");
        std::size_t arity=0;
        switch(i.op){
            case ComputeOp::Constant:break;
            case ComputeOp::Convert:case ComputeOp::ReduceAdd:arity=1;break;
            case ComputeOp::Add:case ComputeOp::Multiply:arity=2;break;
            case ComputeOp::Fma:arity=3;break;
            default:return reject("operation lacks a validated memory/control contract");
        }
        if(i.operands.size()!=arity)return reject("compute instruction has wrong arity");
        for(auto id:i.operands)if(!v.count(id))return reject("compute instruction uses value before definition");
        if(i.op==ComputeOp::Add||i.op==ComputeOp::Multiply||i.op==ComputeOp::Fma){
            for(auto id:i.operands)if(v.at(id).precision!=i.precision||v.at(id).shape!=i.shape)
                return reject("arithmetic operands are incompatible");
        }else if(i.op==ComputeOp::Convert){
            if(v.at(i.operands[0]).shape!=i.shape)return reject("conversion changes tensor shape");
        }else if(i.op==ComputeOp::ReduceAdd){
            const auto& source=v.at(i.operands[0]);
            if(i.axis>=source.shape.size())return reject("reduction axis is out of range");
            auto expected=source.shape;
            expected.erase(expected.begin()+static_cast<std::ptrdiff_t>(i.axis));
            if(expected.empty())expected.push_back(1);
            if(source.precision!=i.precision||expected!=i.shape)return reject("reduction result type or shape mismatch");
        }
        v.emplace(i.result,ComputeValue{i.result,i.precision,i.shape});
    }
    return true;
}
bool CpuExecutor::execute(const ComputeKernel& k,const HostInputs& inputs,HostTensor& output,std::string& error)const{
    if(!Validator{}.validate(k,error))return false;
    if(k.device!=Device::CPU||k.instructions.empty()){error="CPU executor requires a nonempty CPU kernel";return false;}
    if(inputs.size()!=k.values.size()){error="CPU kernel input count mismatch";return false;}
    try{
        HostInputs values;
        std::unordered_map<std::uint32_t,ComputeValue> types;
        for(const auto& v:k.values){
            if(!isFloating(v.precision)){error="CPU reference executor supports floating precision only";return false;}
            std::size_t n=0;
            if(!elementCount(v.shape,n)){error="CPU input shape overflow";return false;}
            auto it=inputs.find(v.id);
            if(it==inputs.end()||it->second.size()!=n){error="CPU tensor length mismatch";return false;}
            HostTensor converted;converted.reserve(n);
            for(double x:it->second)converted.push_back(roundToPrecision(x,v.precision));
            values.emplace(v.id,std::move(converted));types.emplace(v.id,v);
        }
        for(const auto& inst:k.instructions){
            if(!isFloating(inst.precision)){error="CPU reference executor supports floating precision only";return false;}
            std::size_t n=0;
            if(!elementCount(inst.shape,n)){error="CPU result shape overflow";return false;}
            HostTensor result(n);
            const auto operand=[&](std::size_t i)->const HostTensor&{return values.at(inst.operands[i]);};
            auto round=[&](double x){return roundToPrecision(x,inst.precision);};
            switch(inst.op){
                case ComputeOp::Constant:
                    std::fill(result.begin(),result.end(),round(inst.constant));break;
                case ComputeOp::Convert:
                    for(std::size_t i=0;i<n;++i)result[i]=round(operand(0)[i]);break;
                case ComputeOp::Add:case ComputeOp::Multiply:case ComputeOp::Fma:
                    for(std::size_t i=0;i<n;++i){
                        const double a=operand(0)[i],b=operand(1)[i];
                        double x=0;
                        if(inst.op==ComputeOp::Fma){
                            x=inst.precision==Precision::F32?
                                static_cast<double>(std::fma(static_cast<float>(a),static_cast<float>(b),static_cast<float>(operand(2)[i]))):
                                std::fma(a,b,operand(2)[i]);
                        }else if(inst.op==ComputeOp::Add)x=a+b;
                        else x=a*b;
                        result[i]=round(x);
                    }
                    break;
                case ComputeOp::ReduceAdd:{
                    const auto& shape=types.at(inst.operands[0]).shape;
                    std::size_t stride=1;
                    for(std::size_t j=inst.axis+1;j<shape.size();++j)stride*=shape[j];
                    const auto axisLength=shape[inst.axis];
                    for(std::size_t i=0;i<n;++i){
                        const auto base=(i/stride)*axisLength*stride+i%stride;
                        double acc=0;
                        for(std::size_t a=0;a<axisLength;++a)acc=round(acc+operand(0)[base+a*stride]);
                        result[i]=acc;
                    }
                    break;
                }
                default:error="operation has no CPU execution contract";return false;
            }
            values.emplace(inst.result,std::move(result));
            types.emplace(inst.result,ComputeValue{inst.result,inst.precision,inst.shape});
        }
        output=std::move(values.at(k.instructions.back().result));
        return true;
    }catch(const std::exception&){error="CPU kernel allocation or execution failed";return false;}
}

}
