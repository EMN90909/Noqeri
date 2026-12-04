// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <string_view>
#include <iostream>
extern "C" int64_t nqsv_aot_validate_bytes(const uint8_t*,size_t,uint8_t);
extern "C" int64_t nqsv_aot_convert_bytes(const uint8_t*,size_t,uint8_t,uint8_t,size_t,uint8_t,uint8_t*,size_t);
int main(){
 const char* data="id name active country\n1 James 1 Kenya\n2 John 1\n3 Mary 0\n4 Jane 1";
 const char* expected="id,name,active,country\n1,James,true,Kenya\n2,John,true,Kenya\n3,Mary,false,Kenya\n4,Jane,true,Kenya";
 auto p=reinterpret_cast<const uint8_t*>(data);auto n=std::strlen(data);uint8_t out[256]{};
 if(nqsv_aot_validate_bytes(p,n,' ')!=4)return 1;
 auto size=nqsv_aot_convert_bytes(p,n,' ',',',3,0,out,sizeof(out));if(size!=static_cast<int64_t>(std::strlen(expected))||std::memcmp(out,expected,size))return 2;
 const char* typed="@schema id:u8 active:bool\n1 1\n2 0";
 if(nqsv_aot_validate_bytes(reinterpret_cast<const uint8_t*>(typed),std::strlen(typed),' ')!=2)return 3;
 if(nqsv_aot_validate_bytes(nullptr,1,' ')>=0)return 4;
 if(nqsv_aot_convert_bytes(out,8,' ',',',0,0,out,256)>=0)return 5;
 std::cout<<"linked Noqeri validation and conversion ABI passed\n";
}
