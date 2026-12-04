// SPDX-License-Identifier: Apache-2.0
#include "noqeri/nqsv_native.hpp"
#include <iostream>
int main(int argc,char** argv){
 if(argc!=3||std::string_view(argv[1])!="check"){std::cerr<<"usage: nqsv check FILE\n";return 2;}
 const std::filesystem::path path(argv[2]);const auto ext=path.extension();
 const unsigned char sep=ext==".csv"?',':ext==".tsv"?'\t':' ';
 const auto r=noe::nqsv::validate_path(path,sep);
 if(r.status==-4){std::cerr<<"extended typed schema requires the Noqeri reference validator\n";return 1;}
 if(r.status){std::cerr<<"validation failed: "<<r.status<<"\n";return 1;}
 std::cout<<"rows="<<r.rows<<" isa="<<r.isa<<"\n";return 0;
}
