// SPDX-License-Identifier: Apache-2.0
#include "noqeri/nqsv_materialize.hpp"
#include <iostream>
using namespace noe::nqsv;
int main(){
 const auto typed="@schema id:u8 name:str active:bool country:str\n@inherit country\n@delta id\n@dict country Kenya Uganda\n@default active 1\n1 James ~ $0\n~+1 John 0\n@block\n10 Mary 1 $1\n";
 std::vector<Row> rows;Sink sink=[&](const Row& row,bool header){if(!header)rows.push_back(row);return true;};
 auto r=typed_materialize(typed,&sink);if(r.status||r.rows!=3||rows[1]!=Row{"2","John","false","Kenya"}||rows[2]!=Row{"10","Mary","true","Uganda"})return 1;
 for(auto v:{"@schema x:u8\n256","@schema x:str\n\"\\uD800\"","@schema x:f32\n1e100","@schema x:u8\n@delta x\n~+1","@schema x:str\n@dict x a \"a\"\n$0"})if(!typed_materialize(v).status)return 2;
 if(typed_materialize("@schema x:f32 y:f64\n1.25 -2e3").status)return 3;
 std::string data="id country\n1 Kenya\n";for(int i=0;i<20000;++i)data+="2\n";
 uint64_t n=0;Sink check=[&](const Row& row,bool header){if(!header){if(row[1]!="Kenya")return false;++n;}return true;};
 if(materialize(data,' ',check,true)||n!=20001)return 4;
 n=0;if(materialize(data,' ',check,false)||n!=20001)return 5;
 if(!materialize("a b\n1",' ',check,true))return 6;
 std::cout<<"typed and parallel materialization passed\n";return 0;
}
