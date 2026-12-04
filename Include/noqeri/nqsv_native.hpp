// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string_view>
#include <vector>
#include <set>
#include <string>
#include <array>
#include "noqeri/compute_features.hpp"
#if (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(__i386__))
#include <immintrin.h>
#define NQSV_X86_SIMD 1
#endif
#if defined(__aarch64__) && !defined(_MSC_VER)
#include <arm_neon.h>
#define NQSV_ARM_SIMD 1
#endif
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
namespace noe::nqsv {
using View=std::string_view;
using Skip=size_t(*)(const char*,size_t,unsigned char);
inline size_t scalar(const char* p,size_t n,unsigned char sep) {
 size_t i=0; for(;i<n;++i){const auto c=static_cast<unsigned char>(p[i]);if(c==sep||c=='"'||c=='\r'||c=='\n'||c>=128)break;}return i;
}
#if defined(NQSV_X86_SIMD)
__attribute__((target("avx2"))) inline size_t avx2(const char* p,size_t n,unsigned char sep){
 size_t i=0;for(;n-i>=32;i+=32){auto v=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p+i));auto m=_mm256_or_si256(_mm256_cmpeq_epi8(v,_mm256_set1_epi8(static_cast<char>(sep))),_mm256_cmpeq_epi8(v,_mm256_set1_epi8('"')));m=_mm256_or_si256(m,_mm256_or_si256(_mm256_cmpeq_epi8(v,_mm256_set1_epi8('\r')),_mm256_cmpeq_epi8(v,_mm256_set1_epi8('\n'))));const auto bits=static_cast<unsigned>(_mm256_movemask_epi8(_mm256_or_si256(m,v)));if(bits)return i+__builtin_ctz(bits);}return i+scalar(p+i,n-i,sep);
}
__attribute__((target("avx512f,avx512bw"))) inline size_t avx512(const char* p,size_t n,unsigned char sep){
 size_t i=0;for(;n-i>=64;i+=64){auto v=_mm512_loadu_si512(p+i);auto m=_mm512_cmpeq_epi8_mask(v,_mm512_set1_epi8(static_cast<char>(sep)))|_mm512_cmpeq_epi8_mask(v,_mm512_set1_epi8('"'))|_mm512_cmpeq_epi8_mask(v,_mm512_set1_epi8('\r'))|_mm512_cmpeq_epi8_mask(v,_mm512_set1_epi8('\n'))|_mm512_movepi8_mask(v);if(m)return i+__builtin_ctzll(m);}return i+avx2(p+i,n-i,sep);
}
#endif
#if defined(NQSV_ARM_SIMD)
inline size_t neon(const char* p,size_t n,unsigned char sep){
 size_t i=0;for(;n-i>=16;i+=16){auto v=vld1q_u8(reinterpret_cast<const uint8_t*>(p+i));auto m=vorrq_u8(vceqq_u8(v,vdupq_n_u8(sep)),vceqq_u8(v,vdupq_n_u8('"')));m=vorrq_u8(m,vorrq_u8(vceqq_u8(v,vdupq_n_u8('\r')),vceqq_u8(v,vdupq_n_u8('\n'))));m=vorrq_u8(m,vcgeq_u8(v,vdupq_n_u8(128)));if(vmaxvq_u8(m))return i+scalar(p+i,16,sep);}return i+scalar(p+i,n-i,sep);
}
#endif
struct Dispatch { Skip skip; const char* name; };
inline Dispatch dispatch(){
 const auto features=compute::detail::cpuFeatures();
#if defined(NQSV_X86_SIMD)
 unsigned a,b,c,d;
 if((features&NQ_COMPUTE_AVX512F)&&(features&NQ_COMPUTE_AVX2)&&__get_cpuid_count(7,0,&a,&b,&c,&d)&&(b&(1u<<30)))return {avx512,"avx512bw"};
 if(features&NQ_COMPUTE_AVX2)return {avx2,"avx2"};
#endif
#if defined(NQSV_ARM_SIMD)
 if(features&NQ_COMPUTE_NEON)return {neon,"neon"};
#endif
 (void)features;return {scalar,"scalar"};
}
// Validate exactly one non-ASCII scalar; callers own the immutable input.
inline size_t utf8(View v,size_t i){
 const auto b=static_cast<unsigned char>(v[i]);const size_t n=b>=194&&b<=223?2:b>=224&&b<=239?3:b>=240&&b<=244?4:0;
 if(!n||n>v.size()-i)return 0;
 auto s=static_cast<unsigned char>(v[i+1]);if((b==224&&s<160)||(b==237&&s>159)||(b==240&&s<144)||(b==244&&s>143))return 0;
 for(size_t j=1;j<n;++j){auto c=static_cast<unsigned char>(v[i+j]);if(c<128||c>191)return 0;}return n;
}
struct Field { View bytes; bool escaped=false; };
// Zero-copy for ordinary and quoted-unescaped cells. Escaped cells expose raw
// interior bytes and must be decoded explicitly; views borrow the mapping.
inline bool field(View row,size_t& i,unsigned char sep,Skip skip,Field& out){
 const size_t start=i;
 if(i<row.size()&&row[i]=='"'){
  ++i;const size_t begin=i;bool escaped=false;
  while(i<row.size()){
   i+=skip(row.data()+i,row.size()-i,0);
   if(i==row.size())return false;
   auto b=static_cast<unsigned char>(row[i]);
   if(b=='"'){if(i+1<row.size()&&row[i+1]=='"'){i+=2;escaped=true;continue;}out={row.substr(begin,i-begin),escaped};++i;return i==row.size()||row[i]==sep;}
   if(b=='\r'||b=='\n')return false;
   if(b>=128){auto n=utf8(row,i);if(!n)return false;i+=n;}else ++i;
  }return false;
 }
 while(i<row.size()){
  i+=skip(row.data()+i,row.size()-i,sep);if(i==row.size()||row[i]==sep)break;
  auto b=static_cast<unsigned char>(row[i]);if(b=='"'||b=='\r'||b=='\n')return false;
  if(b>=128){auto n=utf8(row,i);if(!n)return false;i+=n;}else ++i;
 }
 out={row.substr(start,i-start),false};return true;
}
inline std::string decode(Field f){if(!f.escaped)return std::string(f.bytes);std::string s;s.reserve(f.bytes.size());for(size_t i=0;i<f.bytes.size();++i){s+=f.bytes[i];if(f.bytes[i]=='"')++i;}return s;}
// Callback is invoked for each cell, with a view valid while row storage lives.
template<class Emit> inline int scan_row(View row,unsigned char sep,Skip skip,Emit emit){
 // Short records cannot fill even one AVX2 vector. Avoid ISA call overhead.
 if(row.size()<32)skip=scalar;
 size_t i=0;int count=0;if(row.empty())return -1;
 if(sep==' ')while(i<row.size()&&row[i]==' ')++i;
 if(i==row.size())return -1;
 for(;;){Field f;if(!field(row,i,sep,skip,f))return -1;
  if(++count>1024)return -2;
  if(!emit(f))return -1;
  if(i==row.size())return count;
  ++i;if(sep==' '){while(i<row.size()&&row[i]==' ')++i;if(i==row.size())return count;}
 }
}
inline size_t next_lf(View v,size_t pos){const auto p=static_cast<const char*>(std::memchr(v.data()+pos,'\n',v.size()-pos));return p?static_cast<size_t>(p-v.data()):v.size();}
inline View row_at(View v,size_t pos,size_t end){auto n=end-pos;if(end<v.size()&&n&&v[end-1]=='\r')--n;return v.substr(pos,n);}
inline bool extended(View v){return v.size()>=7&&v.substr(0,7)=="@schema"&&(v.size()==7||v[7]==' '||v[7]=='\t'||v[7]=='\n'||v[7]=='\r');}
struct Result {int status;uint64_t rows;const char* isa;};
inline Result validate(View data,unsigned char sep,bool parallel=true,Dispatch d=dispatch()){
 if(sep!=' '&&sep!=','&&sep!='\t')return {-1,0,d.name};
 if(data.empty())return {-1,0,d.name};
 if(sep==' '&&extended(data))return {-4,0,d.name};
 auto end=next_lf(data,0);std::set<std::string> names;
 int width=scan_row(row_at(data,0,end),sep,d.skip,[&](Field f){return !f.bytes.empty()&&names.insert(decode(f)).second;});
 if(width<0)return {width,0,d.name};
 if(end==data.size()||end+1==data.size())return {0,0,d.name};
 size_t start=end+1;end=next_lf(data,start);
 auto noop=[](Field){return true;};
 int first=scan_row(row_at(data,start,end),sep,d.skip,noop);if(first<0)return {first,0,d.name};if(first!=width)return {-1,0,d.name};
 if(end==data.size()||end+1==data.size())return {0,1,d.name};
 start=end+1;
 // All later compact rows are independently width-validatable: actual
 // inherited values are needed for materialization, not validation.
 struct Job {View data;unsigned char sep;Skip skip;int width;std::array<size_t,33> cuts{};std::array<uint64_t,32> rows{};std::array<int,32> errors{};};
 Job job{data,sep,d.skip,width};
 size_t blocks=1;
#if defined(NQSV_USE_COMPUTE)
 if(parallel&&data.size()-start>=4*1024*1024)blocks=std::min<size_t>(32,1+(data.size()-start)/(1024*1024));
#else
 (void)parallel;
#endif
 job.cuts[0]=start;size_t used=1;const size_t stride=(data.size()-start)/blocks;
 for(size_t k=1;k<blocks;++k){size_t pos=start+stride*k;if(pos<=job.cuts[used-1])continue;auto e=next_lf(data,pos);if(e==data.size())break;job.cuts[used++]=e+1;}
 job.cuts[used]=data.size();
 auto work=+[](size_t begin,size_t finish,void* context){auto& j=*static_cast<Job*>(context);for(size_t k=begin;k<finish;++k){size_t pos=j.cuts[k];while(pos<j.cuts[k+1]){const auto e=next_lf(j.data,pos);int n=scan_row(row_at(j.data,pos,e),j.sep,j.skip,[](Field){return true;});if(n<0||n>j.width||(j.sep!=' '&&n!=j.width)){j.errors[k]=n<0?n:-1;break;}++j.rows[k];if(e==j.data.size())break;pos=e+1;}}};
#if defined(NQSV_USE_COMPUTE)
 if(used>1){if(nq_compute_parallel_for(0,used,1,work,&job)!=0)return {-5,0,d.name};}else
#endif
 work(0,used,&job);
 uint64_t rows=1;for(size_t k=0;k<used;++k){if(job.errors[k])return {job.errors[k],0,d.name};rows+=job.rows[k];}return {0,rows,d.name};
}
// Noncopyable mapping owns storage; no borrowed views escape validate_path.
// Source must remain immutable while mapped (concurrent truncation is unsafe).
class Mapping {
public:
 View bytes;
 Mapping(const Mapping&)=delete;Mapping& operator=(const Mapping&)=delete;
#if defined(_WIN32)
 HANDLE file=INVALID_HANDLE_VALUE,map=nullptr;void* ptr=nullptr;
 explicit Mapping(const std::filesystem::path& path){file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)return;LARGE_INTEGER n;if(!GetFileSizeEx(file,&n)||n.QuadPart<0||static_cast<uint64_t>(n.QuadPart)>SIZE_MAX)return;if(!n.QuadPart){ok=true;return;}map=CreateFileMappingW(file,nullptr,PAGE_READONLY,0,0,nullptr);if(!map)return;ptr=MapViewOfFile(map,FILE_MAP_READ,0,0,0);if(!ptr)return;bytes=View(static_cast<const char*>(ptr),static_cast<size_t>(n.QuadPart));ok=true;}
 ~Mapping(){if(ptr)UnmapViewOfFile(ptr);if(map)CloseHandle(map);if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);}
#else
 int fd=-1;void* ptr=MAP_FAILED;size_t length=0;
 explicit Mapping(const std::filesystem::path& path){fd=open(path.c_str(),O_RDONLY|O_NONBLOCK);if(fd<0)return;struct stat st{};if(fstat(fd,&st)!=0||!S_ISREG(st.st_mode)||st.st_size<0||static_cast<uint64_t>(st.st_size)>SIZE_MAX)return;length=static_cast<size_t>(st.st_size);if(!length){ok=true;return;}ptr=mmap(nullptr,length,PROT_READ,MAP_PRIVATE,fd,0);if(ptr==MAP_FAILED)return;bytes=View(static_cast<const char*>(ptr),length);ok=true;}
 ~Mapping(){if(ptr!=MAP_FAILED)munmap(ptr,length);if(fd>=0)close(fd);}
#endif
 bool ok=false;
};
inline Result validate_path(const std::filesystem::path& path,unsigned char sep,bool parallel=true){Mapping m(path);if(!m.ok)return {-5,0,"none"};return validate(m.bytes,sep,parallel);}
}
