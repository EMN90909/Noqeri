// SPDX-License-Identifier: Apache-2.0
#include "noqeri/nqsv_materialize.hpp"
#include <iostream>
#if defined(NQSV_LINK_AOT)
extern "C" int64_t nqsv_aot_validate_bytes(const uint8_t*,size_t,uint8_t);
#endif
int main(int argc,char** argv){
 try{
#if defined(NQSV_LINK_AOT)
 if(argc==3&&std::string_view(argv[1])=="check-aot"){
  std::filesystem::path path(argv[2]);auto ext=path.extension();unsigned char sep=ext==".csv"?',':ext==".tsv"?'\t':' ';
  noe::nqsv::Mapping mapping(path);if(!mapping.ok)return 1;
  auto result=nqsv_aot_validate_bytes(reinterpret_cast<const uint8_t*>(mapping.bytes.data()),mapping.bytes.size(),sep);
  if(result<0){std::cerr<<"AOT validation failed: "<<result<<"\n";return 1;}std::cout<<"rows="<<result<<" backend=noqeri-aot\n";return 0;
 }
#endif
 if(argc>=3&&(std::string_view(argv[1])=="check"||std::string_view(argv[1])=="checksum")){
  const std::filesystem::path path(argv[2]);auto ext=path.extension();const unsigned char sep=ext==".csv"?',':ext==".tsv"?'\t':' ';
  if(std::string_view(argv[1])=="checksum"){if(argc!=3&&!(argc==4&&std::string_view(argv[3])=="--serial"))return 2;auto s=noe::nqsv::checksum_path(path,sep,argc==3);if(s.status)return 1;std::cout<<s.rows<<" "<<s.bytes<<"\n";return 0;}
  if(argc!=3)return 2;auto r=noe::nqsv::validate_any_path(path,sep);if(r.status){std::cerr<<"validation failed: "<<r.status<<"\n";return 1;}std::cout<<"rows="<<r.rows<<" isa="<<r.isa<<"\n";return 0;
 }
 if(argc>=6&&std::string_view(argv[1])=="convert"){
  auto sep=[](std::string_view f)->unsigned char{return f=="nqsv"?' ':f=="csv"?',':f=="tsv"?'\t':0;};
  size_t col=0;bool compact=false;
  for(int i=6;i<argc;++i){std::string_view a=argv[i];if(a=="--compact"&&!compact){compact=true;continue;}if(a.substr(0,14)=="--bool-column="&&!col){auto n=a.substr(14);auto r=std::from_chars(n.data(),n.data()+n.size(),col);if(r.ec==std::errc()&&r.ptr==n.data()+n.size()&&col>=1&&col<=1024)continue;}return 2;}
  auto status=noe::nqsv::convert_path(argv[4],argv[5],sep(argv[2]),sep(argv[3]),col,compact);if(status)std::cerr<<"conversion failed: "<<status<<"\n";return status?1:0;
 }
 std::cerr<<"usage: nqsv check|checksum FILE | nqsv convert FROM TO INPUT OUTPUT [--bool-column=N] [--compact]\n";return 2;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
