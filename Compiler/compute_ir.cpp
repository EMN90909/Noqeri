#include "noqeri/compute.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#elif defined(__x86_64__)
#include <cpuid.h>
#endif
namespace noe::compute {
namespace {
std::uint32_t fbits(float v){std::uint32_t b;std::memcpy(&b,&v,4);return b;}
float fvalue(std::uint32_t b){float v;std::memcpy(&v,&b,4);return v;}
std::uint32_t rshift(std::uint32_t v,unsigned n){if(!n)return v;auto q=v>>n,r=v&((1u<<n)-1),h=1u<<(n-1);return q+(r>h||(r==h&&(q&1)));}
std::uint16_t halfEncode(float v){auto b=fbits(v),s=(b>>16)&0x8000u,e=(b>>23)&255u,m=b&0x7fffffu;if(e==255)return s|(m?0x7e00u:0x7c00u);int x=int(e)-127+15;if(x>=31)return s|0x7bffu;if(x<=0){if(x<-10)return s;return s|rshift((1u<<23)|m,unsigned(14-x));}auto hm=rshift(m,13);if(hm==1024){hm=0;++x;}if(x>=31)return s|0x7bffu;return s|(unsigned(x)<<10)|hm;}
float halfDecode(std::uint16_t h){auto s=std::uint32_t(h&0x8000u)<<16,e=(h>>10)&31u,m=h&1023u,b=0u;if(!e){if(!m)b=s;else{int x=-14;while(!(m&1024u)){m<<=1;--x;}b=s|(unsigned(x+127)<<23)|((m&1023u)<<13);}}else if(e==31)b=s|0x7f800000u|(m<<13);else b=s|((e+112u)<<23)|(m<<13);return fvalue(b);}
std::uint8_t f8encode(double v,bool e5){auto s=std::signbit(v)?128u:0u;int mb=e5?2:3,maxe=(1<<(e5?5:4))-1;if(std::isnan(v))return s|(maxe<<mb)|(e5?1:7);if(std::isinf(v))return s|(e5?0x7c:0x7e);if(v==0)return s;int bias=e5?15:7;double a=std::fabs(v);int ex=int(std::floor(std::log2(a))),q=ex+bias;if(q>=maxe)q=maxe-1;if(q<=0){auto m=unsigned(std::llround(a/std::ldexp(1.0,1-bias-mb)));return s|std::min(m,1u<<mb);}auto m=unsigned(std::llround((a/std::ldexp(1.0,ex)-1)*(1u<<mb)));if(m==(1u<<mb)){m=0;++q;}if(q>=maxe)q=maxe-1;return s|(unsigned(q)<<mb)|m;}
double f8decode(std::uint8_t b,bool e5){int mb=e5?2:3,bias=e5?15:7,maxe=(1<<(e5?5:4))-1,e=(b>>mb)&maxe,m=b&((1<<mb)-1);double v;if(!e)v=std::ldexp(double(m),1-bias-mb);else if(e==maxe&&e5){if(m)return std::numeric_limits<double>::quiet_NaN();return b&128?-INFINITY:INFINITY;}else if(e==maxe&&!e5&&m==7)return std::numeric_limits<double>::quiet_NaN();else v=std::ldexp(1.0+double(m)/(1<<mb),e-bias);return b&128?-v:v;}
}
const char* precisionName(Precision p){switch(p){case Precision::F64:return"f64";case Precision::F32:return"f32";case Precision::F16:return"f16";case Precision::BF16:return"bf16";case Precision::F8E4M3:return"f8e4m3";case Precision::F8E5M2:return"f8e5m2";case Precision::I64:return"i64";case Precision::I32:return"i32";case Precision::I16:return"i16";case Precision::I8:return"i8";case Precision::I4:return"i4";}return"unknown";}
std::size_t storageBytes(Precision p){return p==Precision::I4||p==Precision::I8||p==Precision::F8E4M3||p==Precision::F8E5M2?1:p==Precision::F16||p==Precision::BF16||p==Precision::I16?2:p==Precision::F32||p==Precision::I32?4:8;}
bool isFloating(Precision p){return p<=Precision::F8E5M2;} bool isSigned(Precision p){return isFloating(p)||p>=Precision::I64;}
std::uint16_t encodeF16(double v){return halfEncode(float(v));} double decodeF16(std::uint16_t v){return halfDecode(v);}
std::uint16_t encodeBF16(double v){return std::uint16_t(rshift(fbits(float(v)),16));} double decodeBF16(std::uint16_t v){return fvalue(std::uint32_t(v)<<16);}
std::uint8_t encodeFP8(double v,Precision p){return f8encode(v,p==Precision::F8E5M2);} double decodeFP8(std::uint8_t v,Precision p){return f8decode(v,p==Precision::F8E5M2);}
std::int64_t convertInteger(double v,Precision p){if(p==Precision::I64)return std::llround(v);int bits=p==Precision::I4?4:p==Precision::I8?8:p==Precision::I16?16:32;auto lo=-(1ll<<(bits-1)),hi=(1ll<<(bits-1))-1;return std::max(lo,std::min(hi,std::llround(v)));}
double quantizeNormalized(double v,Precision p){double scale=p==Precision::I4?7:p==Precision::I8?127:p==Precision::I16?32767:p==Precision::I32?2147483647:1;return std::round(std::max(-1.0,std::min(1.0,v))*scale)/scale;}
double roundToPrecision(double v,Precision p){if(p==Precision::F64)return v;if(p==Precision::F32)return float(v);if(p==Precision::F16)return decodeF16(encodeF16(v));if(p==Precision::BF16)return decodeBF16(encodeBF16(v));if(p==Precision::F8E4M3||p==Precision::F8E5M2)return decodeFP8(encodeFP8(v,p),p);return double(convertInteger(v,p));}
std::uint8_t packInt4(std::int8_t v){int x=std::max(-8,std::min(7,int(v)));return std::uint8_t(x<0?x+16:x);} std::int8_t unpackInt4(std::uint8_t b,bool high){int x=(b>>(high?4:0))&15;return std::int8_t((x&8)?x-16:x);}
std::int8_t PackedInt4::get(std::size_t i)const{if(i>=count_)throw std::out_of_range("packed int4 index");return unpackInt4(bytes_[i/2],i&1);} void PackedInt4::set(std::size_t i,std::int8_t v){if(i>=count_)throw std::out_of_range("packed int4 index");auto n=packInt4(v);if(i&1)bytes_[i/2]=std::uint8_t((bytes_[i/2]&15)|(n<<4));else bytes_[i/2]=std::uint8_t((bytes_[i/2]&240)|n);}
HardwareCapabilities detectHardware(){HardwareCapabilities h;
#if defined(_M_X64)||defined(_M_IX86)||defined(__x86_64__)||defined(__i386__)
 h.architecture="x86_64";unsigned a=0,b=0,c=0,d=0;bool osx=false,avx=false;
#if defined(_MSC_VER)
 int r[4];__cpuidex(r,1,0);a=r[0];b=r[1];c=unsigned(r[2]);d=unsigned(r[3]);
#else
 __get_cpuid(1,&a,&b,&c,&d);
#endif
 h.sse42=c&(1u<<20);osx=c&(1u<<27);avx=osx&&(c&(1u<<28));
#if defined(_MSC_VER)
 if(osx)avx=avx&&((_xgetbv(0)&6)==6);if(avx){int r[4];__cpuidex(r,7,0);b=unsigned(r[1]);h.avx2=b&(1u<<5);h.avx512f=(b&(1u<<16))&&((_xgetbv(0)&0xe6)==0xe6);}
#else
 if(avx){unsigned x=0,y=0;__asm__ volatile("xgetbv":"=a"(x),"=d"(y):"c"(0));auto z=(std::uint64_t(y)<<32)|x;if(z&6){__get_cpuid_count(7,0,&a,&b,&c,&d);h.avx2=b&(1u<<5);h.avx512f=(b&(1u<<16))&&((z&0xe6)==0xe6);}}
#endif
 h.fma=avx&&(c&(1u<<12));h.f16c=avx&&(c&(1u<<29));
#elif defined(__aarch64__)||defined(__arm__)
 h.architecture=sizeof(void*)==8?"aarch64":"arm";h.neon=true;
#else
 h.architecture="unknown";
#endif
 h.description=std::string("arch=")+h.architecture;return h;}
bool Validator::validate(const ComputeKernel& k,std::string& e)const{if(k.name.empty()){e="compute kernel has no name";return false;}if(!k.workgroupSize||k.workgroupSize>1024){e="compute workgroup size is outside 1..1024";return false;}std::unordered_map<std::uint32_t,ComputeValue> v;for(auto x:k.values){if(!x.id||!v.emplace(x.id,x).second){e="duplicate or zero compute value id";return false;}if(x.shape.empty()){e="compute value has no shape";return false;}for(auto d:x.shape)if(!d){e="compute value has zero dimension";return false;}}for(auto i:k.instructions){if(!i.result||v.count(i.result)){e="duplicate or zero compute instruction result id";return false;}auto ar=i.op==ComputeOp::Fma?3:i.op==ComputeOp::Convert?1:(i.op==ComputeOp::Add||i.op==ComputeOp::Multiply?2:0);if(ar&&i.operands.size()!=ar){e="compute instruction has wrong arity";return false;}for(auto id:i.operands)if(!v.count(id)){e="compute instruction uses value before definition";return false;}if(i.op==ComputeOp::Add||i.op==ComputeOp::Multiply||i.op==ComputeOp::Fma){auto&q=v.at(i.operands[0]);if(i.precision!=q.precision||i.shape!=q.shape){e="arithmetic result type does not match operand";return false;}for(auto id:i.operands)if(v.at(id).precision!=i.precision||v.at(id).shape!=i.shape){e="arithmetic operands are incompatible";return false;}}if(i.op==ComputeOp::ReduceAdd&&(i.operands.size()!=1||i.axis>=i.shape.size())){e="reduction axis is out of range";return false;}v.emplace(i.result,ComputeValue{i.result,i.precision,i.shape});}return true;}
}
