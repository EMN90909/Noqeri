// SPDX-License-Identifier: Apache-2.0
#include "noqeri/nqsv_native.hpp"
#include <iostream>
#include <fstream>
#include <chrono>
using namespace noe::nqsv;
int main(int argc,char**argv){
 if(argc!=2)return 2;
 const Dispatch s{scalar,"scalar"}; const auto d=dispatch();
 const std::pair<const char*,int> cases[]={{"a b\n1 2\n3",0},{"a b\n1", -1},{"a b\n1 2\n\n",-1},{"a a\n1 2",-1},{"a b\r\n1 2\r\n",0},{"a b\n1 \"two words\"",0},{"a b\n1 \"bad",-1},{"a b\n1 \xc0\x80",-1},{"a b\n1 \xc3\xa9",0},{"a b\n1 2\n3 4 5",-1},{"@schema a:u8\n1",-4}};
 for(auto c:cases){auto a=validate(c.first,' ',false,s),b=validate(c.first,' ',false,d);if(a.status!=c.second||a.status!=b.status||a.rows!=b.rows)return 3;}
 // Force vector-sized fields and special bytes at all vector boundaries.
 for(size_t n=1;n<=160;++n){
  std::string field_text(n,'x');std::string file="a b\n"+field_text+" \""+field_text+"\"\n";
  auto a=validate(file,' ',false,s),b=validate(file,' ',false,d);if(a.status||a.rows!=1||a.status!=b.status||a.rows!=b.rows)return 9;
  for(size_t i=0;i<n;++i){std::string probe=field_text;probe[i]=' ';if(d.skip(probe.data(),probe.size(),' ')!=i)return 10;}
 }
 std::string input="id name active country\n1 James 1 Kenya\n";constexpr uint64_t rows=1000000;for(uint64_t i=1;i<rows;++i)input+="2 John 1\n";
 {std::ofstream o(argv[1],std::ios::binary);o<<input;if(!o)return 4;}
 auto m=validate_path(argv[1],' ',true);if(m.status||m.rows!=rows)return 5;
 for(bool parallel:{false,true})for(auto isa:{s,d}){
  std::vector<double> ms;
  for(int rep=0;rep<5;++rep){auto t=std::chrono::steady_clock::now();auto r=validate(input,' ',parallel,isa);auto e=std::chrono::steady_clock::now();if(r.status||r.rows!=rows)return 6;ms.push_back(std::chrono::duration<double,std::milli>(e-t).count());}
  std::sort(ms.begin(),ms.end());std::cout<<"NQSV_BENCH isa="<<isa.name<<" parallel="<<parallel<<" rows="<<rows<<" bytes="<<input.size()<<" median_ms="<<ms[2]<<" rows_per_second="<<rows*1000/ms[2]<<" MiB_per_second="<<input.size()*1000/ms[2]/1048576<<"\n";
 }
 // Invalid row near the end of a parallel block must fail, not disappear.
 input+="2 John 1 extra excess\n";if(validate(input,' ',true,d).status==0)return 11;
 // The real mapping outlives borrowed field views.
 Mapping map(argv[1]);if(!map.ok)return 7;size_t pos=0;Field f;if(!field(map.bytes.substr(0,22),pos,' ',d.skip,f)||f.bytes!="id"||f.bytes.data()!=map.bytes.data())return 8;
 return 0;
}
