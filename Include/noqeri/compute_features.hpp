#pragma once
#include "compute_runtime.h"
#if defined(__linux__) && (defined(__aarch64__) || defined(__arm__))
#include <sys/auxv.h>
#include <asm/hwcap.h>
#elif defined(_WIN32) && (defined(_M_ARM64) || defined(_M_ARM))
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#elif defined(__x86_64__) || defined(__i386__)
#include <cpuid.h>
#endif
namespace noe::compute::detail {
inline nq_compute_feature_mask cpuFeatures(){
    nq_compute_feature_mask mask=0;
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    int r[4]; __cpuidex(r,0,0); const int maxLeaf=r[0]; if(maxLeaf<1)return 0; __cpuidex(r,1,0); unsigned c=static_cast<unsigned>(r[2]);
    const bool osx=(c&(1u<<27))!=0; bool avx=osx&&(c&(1u<<28));
    if (osx) avx=avx&&((_xgetbv(0)&6)==6);
    if(c&(1u<<20)) mask|=NQ_COMPUTE_SSE42;
    if(avx&&(c&(1u<<12))) mask|=NQ_COMPUTE_FMA;
    if(avx&&(c&(1u<<29))) mask|=NQ_COMPUTE_F16C;
    if(avx&&maxLeaf>=7){__cpuidex(r,7,0);unsigned b=static_cast<unsigned>(r[1]);if(b&(1u<<5))mask|=NQ_COMPUTE_AVX2;if((b&(1u<<16))&&((_xgetbv(0)&0xe6)==0xe6))mask|=NQ_COMPUTE_AVX512F;}
#elif defined(__x86_64__) || defined(__i386__)
    unsigned a=0,b=0,c=0,d=0;
    if(__get_cpuid(1,&a,&b,&c,&d)){if(d&(1u<<26))mask|=NQ_COMPUTE_SSE2;if(c&(1u<<20))mask|=NQ_COMPUTE_SSE42;const bool osx=c&(1u<<27);bool avx=osx&&(c&(1u<<28));unsigned x=0,y=0;if(osx){__asm__ volatile("xgetbv":"=a"(x),"=d"(y):"c"(0));avx=avx&&(((static_cast<unsigned long long>(y)<<32)|x)&6)==6;}if(avx&&(c&(1u<<12)))mask|=NQ_COMPUTE_FMA;if(avx&&(c&(1u<<29)))mask|=NQ_COMPUTE_F16C;if(avx&&__get_cpuid_count(7,0,&a,&b,&c,&d)){if(b&(1u<<5))mask|=NQ_COMPUTE_AVX2;if((b&(1u<<16))&&((static_cast<unsigned long long>(y)<<32|x)&0xe6)==0xe6)mask|=NQ_COMPUTE_AVX512F;}if(avx&&__get_cpuid_count(7,1,&a,&b,&c,&d)){if((d&(1u<<19))&&((static_cast<unsigned long long>(y)<<32|x)&0xe6)==0xe6)mask|=NQ_COMPUTE_AVX10;}}
#elif defined(__aarch64__) || defined(__arm__) || defined(_M_ARM64) || defined(_M_ARM)
#if defined(__linux__)
    const auto hw=getauxval(AT_HWCAP);
#if defined(HWCAP_ASIMD)
    if(hw&HWCAP_ASIMD)mask|=NQ_COMPUTE_NEON;
#elif defined(HWCAP_NEON)
    if(hw&HWCAP_NEON)mask|=NQ_COMPUTE_NEON;
#endif
#if defined(HWCAP_SVE)
    if(hw&HWCAP_SVE)mask|=NQ_COMPUTE_SVE;
#endif
#if defined(AT_HWCAP2) && defined(HWCAP2_SVE2)
    if(getauxval(AT_HWCAP2)&HWCAP2_SVE2)mask|=NQ_COMPUTE_SVE2;
#endif
#elif defined(_WIN32) && defined(PF_ARM_NEON_INSTRUCTIONS_AVAILABLE)
    if(IsProcessorFeaturePresent(PF_ARM_NEON_INSTRUCTIONS_AVAILABLE))mask|=NQ_COMPUTE_NEON;
#elif defined(__APPLE__) && defined(__aarch64__)
    mask|=NQ_COMPUTE_NEON;
#endif
#elif defined(__riscv)
#if defined(__linux__)
    if(getauxval(AT_HWCAP)&(1ul<<('V'-'A')))mask|=NQ_COMPUTE_RVV;
#elif defined(__riscv_v)
    mask|=NQ_COMPUTE_RVV;
#endif
#endif
    return mask;
}
}
