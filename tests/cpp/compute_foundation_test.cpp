#include "noqeri/compute.hpp"
#include "noqeri/compute_runtime.h"
#include "noqeri/gpu_backend.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>
static void addRange(size_t b,size_t e,void *p){auto *v=static_cast<std::vector<int>*>(p);for(size_t i=b;i<e;++i)(*v)[i]++;}
int main(){
    using namespace noe::compute;
    assert(std::string(precisionName(Precision::BF16))=="bf16");
    assert(storageBytes(Precision::I4)==1&&unpackInt4(packInt4(-3),false)==-3);
    assert(std::fabs(roundToPrecision(1.0/3.0,Precision::F32)-static_cast<float>(1.0/3.0))<1e-12);
    ComputeKernel k;k.name="add";k.workgroupSize=64;k.values={{1,Precision::F32,{1024}},{2,Precision::F32,{1024}}};
    k.instructions.push_back({ComputeOp::Add,3,{1,2},Precision::F32,{1024}});
    std::string error;assert(Validator{}.validate(k,error));std::string wgsl;
    assert(noe::spark::Backend{}.emit(k,noe::spark::Target::WGSL,wgsl,error));assert(wgsl.find("@compute")!=std::string::npos);
    assert(!noe::spark::Backend{}.emit(k,noe::spark::Target::PTX,wgsl,error));assert(error.find("not available")!=std::string::npos);
    std::vector<int> values(10000);assert(nq_compute_parallel_for(0,values.size(),127,addRange,&values)==0);for(int v:values)assert(v==1);
    void *memory=nq_compute_aligned_alloc(64,4096);assert(memory&&reinterpret_cast<uintptr_t>(memory)%64==0);nq_compute_aligned_free(memory);
    auto *event=nq_compute_event_create();assert(event);assert(nq_compute_event_wait(event,0)==1);nq_compute_event_signal(event);assert(nq_compute_event_wait(event,1000000)==0);nq_compute_event_destroy(event);assert(nq_compute_monotonic_ns()!=0);
    std::cout<<"compute foundation: PASS features="<<nq_compute_cpu_features()<<"\n";
}
