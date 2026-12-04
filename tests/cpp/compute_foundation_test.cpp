#include "noqeri/compute.hpp"
#include "noqeri/compute_runtime.h"
#include "noqeri/gpu_backend.hpp"
#include "noqeri/compute_lowering.hpp"
#include <cmath>
#include <atomic>
#include <limits>
#include <stdexcept>
#include <thread>
#include <iostream>
#include <string>
#include <vector>
static int failures=0; static void expect(bool ok,const char* what){if(!ok){std::cerr<<"FAIL: "<<what<<"\n";++failures;}}
static void addRange(size_t b,size_t e,void* p){auto*v=static_cast<std::vector<int>*>(p);for(size_t i=b;i<e;++i)(*v)[i]++;}
struct Boundary { size_t begin,end; std::atomic<size_t> total{0}; std::atomic<bool> invalid{false}; };
static void checkRange(size_t b,size_t e,void* p){
 auto& r=*static_cast<Boundary*>(p);
 if(b<r.begin||e>r.end||b>=e)r.invalid.store(true);
 else r.total.fetch_add(e-b);
}
static void nestedRange(size_t b,size_t e,void* context){
 auto* count=static_cast<std::atomic<size_t>*>(context);
 auto add=[](size_t first,size_t last,void* ctx){static_cast<std::atomic<size_t>*>(ctx)->fetch_add(last-first);};
 if(nq_compute_parallel_for(b,e,1,add,count)!=0)throw std::runtime_error("nested parallel");
}
int main(){using namespace noe::compute;
 expect(std::string(precisionName(Precision::BF16))=="bf16","precision name");
 expect(isSigned(Precision::I8)&&isSigned(Precision::I4)&&isSigned(Precision::F32),"signed classification");
 expect(storageBytes(Precision::I4)==1&&unpackInt4(packInt4(-3),false)==-3,"single int4");
 PackedInt4 packed(5);for(size_t i=0;i<packed.size();++i)packed.set(i,static_cast<int8_t>(i)-4);for(size_t i=0;i<packed.size();++i)expect(packed.get(i)==static_cast<int8_t>(i)-4,"packed int4 round trip");expect(packed.bytes().size()==3,"odd int4 storage");
 expect(decodeF16(encodeF16(65519.0))==65504.0,"half finite saturation");
 expect(encodeF16(std::ldexp(1.0,-24))==1,"half subnormal");expect(std::isinf(decodeF16(encodeF16(INFINITY))),"half infinity");expect(std::isnan(decodeFP8(encodeFP8(NAN,Precision::F8E5M2),Precision::F8E5M2)),"fp8 nan");expect(decodeFP8(encodeFP8(1000000,Precision::F8E4M3),Precision::F8E4M3)==448,"fp8 finite saturation");expect(convertInteger(300,Precision::I8)==127,"integer saturation");expect(std::fabs(quantizeNormalized(0.5,Precision::I8)-0.5)<.01,"normalized quantization");
 for(auto precision:{Precision::F8E4M3,Precision::F8E5M2})for(unsigned i=0;i<256;++i){
    const auto code=static_cast<std::uint8_t>(i);
    const double v=decodeFP8(code,precision);
    if(std::isfinite(v))expect(encodeFP8(v,precision)==code,"exhaustive finite FP8 round trip");
 }
 for(unsigned i=0;i<65536;++i){
    const auto code=static_cast<std::uint16_t>(i);
    if(std::isfinite(decodeF16(code)))expect(encodeF16(decodeF16(code))==code,"exhaustive finite F16 round trip");
    if(std::isfinite(decodeBF16(code)))expect(encodeBF16(decodeBF16(code))==code,"exhaustive finite BF16 round trip");
 }
 expect(encodeFP8(256,Precision::F8E4M3)==0x78,"E4M3 maximum exponent");
 expect(encodeFP8(448,Precision::F8E4M3)==0x7e,"E4M3 maximum finite");
 expect(encodeFP8(65536,Precision::F8E5M2)==0x7b,"E5M2 exact saturation");
 expect(encodeFP8(1.0625,Precision::F8E4M3)==0x38,"FP8 tie to even down");
 expect(encodeFP8(1.1875,Precision::F8E4M3)==0x3a,"FP8 tie to even up");
 expect(encodeF16(std::nextafter(1.00048828125,2.0))==0x3c01,"F16 direct binary64 rounding");
 expect(encodeBF16(std::nextafter(1.00390625,2.0))==0x3f81,"BF16 direct binary64 rounding");
 expect(convertInteger(INFINITY,Precision::I64)==std::numeric_limits<std::int64_t>::max(),"i64 positive saturation");
 expect(convertInteger(-INFINITY,Precision::I64)==std::numeric_limits<std::int64_t>::min(),"i64 negative saturation");
 expect(convertInteger(NAN,Precision::I64)==0,"integer NaN policy");
 ComputeKernel k;k.name="add";k.workgroupSize=64;k.values={{1,Precision::F32,{1024}},{2,Precision::F32,{1024}}};k.instructions.push_back({ComputeOp::Add,3,{1,2},Precision::F32,{1024}});std::string error,wgsl;expect(Validator{}.validate(k,error),"valid compute IR");expect(noe::spark::Backend{}.emit(k,noe::spark::Target::WGSL,wgsl,error),"WGSL lowering");expect(wgsl.find(".data[i] +")!=std::string::npos,"WGSL addition");expect(wgsl.find("storage")!=std::string::npos,"WGSL buffers");expect(wgsl.find("arrayLength(&b1.data)")!=std::string::npos&&wgsl.find("i >= 1024u")!=std::string::npos,"WGSL logical and input bounds");expect(!noe::spark::Backend{}.emit(k,noe::spark::Target::PTX,wgsl,error),"unsupported GPU rejection");
 ComputeKernel bad=k;bad.instructions.push_back({ComputeOp::Multiply,4,{3,99},Precision::F32,{1024}});expect(!Validator{}.validate(bad,error),"use before definition rejection");
 bad=k;bad.values[0].shape={std::numeric_limits<size_t>::max(),2};expect(!Validator{}.validate(bad,error),"shape overflow rejected");
 bad=k;bad.instructions[0]={ComputeOp::ReduceAdd,3,{1},Precision::F32,{1},0.0,0};expect(Validator{}.validate(bad,error),"scalar reduction shape");
 bad.instructions[0].axis=1;expect(!Validator{}.validate(bad,error),"source reduction axis");
 bad=k;bad.instructions[0].op=ComputeOp::VectorStore;expect(!Validator{}.validate(bad,error),"uncontracted memory op rejected");
 HostInputs inputs{{1,HostTensor(1024,2.0)},{2,HostTensor(1024,3.0)}};
 HostTensor result;
 expect(CpuExecutor{}.execute(k,inputs,result,error)&&result==HostTensor(1024,5.0),"CPU elementwise execution");
 auto chained=k;chained.instructions.push_back({ComputeOp::Fma,4,{3,2,1},Precision::F32,{1024}});
 expect(CpuExecutor{}.execute(chained,inputs,result,error)&&result==HostTensor(1024,17.0),"CPU chained FMA");
 ComputeKernel reduce;reduce.name="reduce";reduce.values={{1,Precision::F32,{2,3}}};
 reduce.instructions={{ComputeOp::ReduceAdd,2,{1},Precision::F32,{2},0.0,1}};
 expect(CpuExecutor{}.execute(reduce,{{1,{1,2,3,4,5,6}}},result,error)&&result==HostTensor({6,15}),"CPU row reduction");
 reduce.instructions[0].axis=0;reduce.instructions[0].shape={3};
 expect(CpuExecutor{}.execute(reduce,{{1,{1,2,3,4,5,6}}},result,error)&&result==HostTensor({5,7,9}),"CPU column reduction");
 inputs[1].pop_back();expect(!CpuExecutor{}.execute(k,inputs,result,error)&&result==HostTensor({5,7,9}),"CPU failure does not modify result");
 noe::NirFunction scalar;scalar.name="affine";scalar.params={"a","b"};
 noe::Type floating;floating.kind=noe::TypeKind::Float;
 scalar.paramTypes={floating,floating};scalar.resultType=floating;
 noe::NirInstruction loadA;loadA.op=noe::NirOp::Load;loadA.dest=0;loadA.type=floating;loadA.text="a";
 auto loadB=loadA;loadB.dest=1;loadB.text="b";
 noe::NirInstruction add;add.op=noe::NirOp::Binary;add.dest=2;add.type=floating;add.args={0,1};add.text="+";
 noe::NirInstruction constant;constant.op=noe::NirOp::Const;constant.dest=3;constant.type=floating;constant.literal=2.0;
 auto mul=add;mul.dest=4;mul.text="*";mul.args={2,3};
 noe::NirInstruction ret;ret.op=noe::NirOp::Return;ret.args={4};
 scalar.code={loadA,loadB,add,constant,mul,ret};
 ComputeKernel lifted;
 expect(lowerElementwise(scalar,{2},Precision::F64,lifted,error),"typed NIR elementwise lowering");
 expect(CpuExecutor{}.execute(lifted,{{1,{1,2}},{2,{3,4}}},result,error)&&result==HostTensor({8,12}),"lifted source CPU execution");
 expect(lowerElementwise(scalar,{2},Precision::F32,lifted,error)&&noe::spark::Backend{}.emit(lifted,noe::spark::Target::WGSL,wgsl,error)&&wgsl.find("2.000000000e+00")!=std::string::npos,"lifted WGSL constant and output conversion");
 scalar.code[2].op=noe::NirOp::Call;expect(!lowerElementwise(scalar,{2},Precision::F64,lifted,error),"effectful source rejected");
 const auto cap=detectHardware();const auto mask=nq_compute_cpu_features();
 expect(cap.avx2==bool(mask&NQ_COMPUTE_AVX2)&&cap.fma==bool(mask&NQ_COMPUTE_FMA)&&cap.neon==bool(mask&NQ_COMPUTE_NEON),"shared CPU detection");
 Boundary boundary{std::numeric_limits<size_t>::max()-101,std::numeric_limits<size_t>::max()};
 expect(nq_compute_parallel_for(boundary.begin,boundary.end,3,checkRange,&boundary)==0&&boundary.total.load()==101&&!boundary.invalid.load(),"parallel SIZE_MAX boundary");
 expect(nq_compute_parallel_for(0,1,1,[](size_t,size_t,void*){throw std::runtime_error("callback");},nullptr)==-2,"callback failure contained");
 std::atomic<size_t> nested{0};
 for(int i=0;i<5;++i)expect(nq_compute_parallel_for(0,100,9,nestedRange,&nested)==0,"persistent nested parallel execution");
 expect(nested.load()==500,"nested parallel exact coverage");
 std::vector<int> values(10000);expect(nq_compute_parallel_for(0,values.size(),127,addRange,&values)==0,"parallel for");for(int v:values)expect(v==1,"parallel result");void* memory=nq_compute_aligned_alloc(64,4096);expect(memory&&reinterpret_cast<uintptr_t>(memory)%64==0,"aligned allocation");nq_compute_aligned_free(memory);auto* event=nq_compute_event_create();expect(event!=nullptr,"event create");expect(nq_compute_event_wait(event,0)==1,"event timeout");nq_compute_event_signal(event);expect(nq_compute_event_wait(event,1000000)==0,"event signal");nq_compute_event_destroy(event);
 auto* shared=nq_compute_event_create();expect(shared&&nq_compute_event_retain(shared)==0,"retain event");
 if(shared){std::thread signaler([shared]{nq_compute_event_signal(shared);nq_compute_event_destroy(shared);});expect(nq_compute_event_wait(shared,UINT64_MAX)==0,"retained asynchronous event");signaler.join();nq_compute_event_destroy(shared);}
 expect(nq_compute_monotonic_ns()!=0,"monotonic clock");
 if(failures){std::cerr<<failures<<" compute checks failed\n";return 1;}std::cout<<"compute foundation: PASS features="<<nq_compute_cpu_features()<<"\n";return 0;
}
