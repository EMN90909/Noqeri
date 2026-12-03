#include "noqeri/compute.hpp"
#include "noqeri/compute_runtime.h"
#include "noqeri/gpu_backend.hpp"
#include <cmath>
#include <iostream>
#include <string>
#include <vector>
static int failures=0; static void expect(bool ok,const char* what){if(!ok){std::cerr<<"FAIL: "<<what<<"\n";++failures;}}
static void addRange(size_t b,size_t e,void* p){auto*v=static_cast<std::vector<int>*>(p);for(size_t i=b;i<e;++i)(*v)[i]++;}
int main(){using namespace noe::compute;
 expect(std::string(precisionName(Precision::BF16))=="bf16","precision name");
 expect(isSigned(Precision::I8)&&isSigned(Precision::I4)&&isSigned(Precision::F32),"signed classification");
 expect(storageBytes(Precision::I4)==1&&unpackInt4(packInt4(-3),false)==-3,"single int4");
 PackedInt4 packed(5);for(size_t i=0;i<packed.size();++i)packed.set(i,static_cast<int8_t>(i)-4);for(size_t i=0;i<packed.size();++i)expect(packed.get(i)==static_cast<int8_t>(i)-4,"packed int4 round trip");expect(packed.bytes().size()==3,"odd int4 storage");
 expect(decodeF16(encodeF16(65519.0))==65504.0,"half finite saturation");
 expect(decodeF16(encodeF16(6.103515625e-5))>0,"half subnormal");expect(std::isinf(decodeF16(encodeF16(INFINITY))),"half infinity");expect(std::isnan(decodeFP8(encodeFP8(NAN,Precision::F8E5M2),Precision::F8E5M2)),"fp8 nan");expect(decodeFP8(encodeFP8(1000000,Precision::F8E4M3),Precision::F8E4M3)<=448,"fp8 finite saturation");expect(convertInteger(300,Precision::I8)==127,"integer saturation");expect(std::fabs(quantizeNormalized(0.5,Precision::I8)-0.5)<.01,"normalized quantization");
 ComputeKernel k;k.name="add";k.workgroupSize=64;k.values={{1,Precision::F32,{1024}},{2,Precision::F32,{1024}}};k.instructions.push_back({ComputeOp::Add,3,{1,2},Precision::F32,{1024}});std::string error,wgsl;expect(Validator{}.validate(k,error),"valid compute IR");expect(noe::spark::Backend{}.emit(k,noe::spark::Target::WGSL,wgsl,error),"WGSL lowering");expect(wgsl.find(".data[i] +")!=std::string::npos,"WGSL addition");expect(wgsl.find("storage")!=std::string::npos,"WGSL buffers");expect(!noe::spark::Backend{}.emit(k,noe::spark::Target::PTX,wgsl,error),"unsupported GPU rejection");
 ComputeKernel bad=k;bad.instructions.push_back({ComputeOp::Multiply,4,{3,99},Precision::F32,{1024}});expect(!Validator{}.validate(bad,error),"use before definition rejection");
 std::vector<int> values(10000);expect(nq_compute_parallel_for(0,values.size(),127,addRange,&values)==0,"parallel for");for(int v:values)expect(v==1,"parallel result");void* memory=nq_compute_aligned_alloc(64,4096);expect(memory&&reinterpret_cast<uintptr_t>(memory)%64==0,"aligned allocation");nq_compute_aligned_free(memory);auto* event=nq_compute_event_create();expect(event!=nullptr,"event create");expect(nq_compute_event_wait(event,0)==1,"event timeout");nq_compute_event_signal(event);expect(nq_compute_event_wait(event,1000000)==0,"event signal");nq_compute_event_destroy(event);expect(nq_compute_monotonic_ns()!=0,"monotonic clock");
 if(failures){std::cerr<<failures<<" compute checks failed\n";return 1;}std::cout<<"compute foundation: PASS features="<<nq_compute_cpu_features()<<"\n";return 0;
}
