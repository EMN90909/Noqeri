// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "noqeri/nqsv_native.hpp"
#include <fstream>
#include <random>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <functional>
#include <memory>
#include <system_error>
namespace noe::nqsv {
using Row=std::vector<std::string>;
using Sink=std::function<bool(const Row&,bool)>;
// Materialize explicit cells on Compute workers, then resolve compact suffixes
// in original order. Memory is bounded by a batch (plus one oversized record).
inline int materialize(View data,unsigned char sep,const Sink& sink,bool parallel=true){
 if(sep!=' '&&sep!=','&&sep!='\t')return -1;
 if(data.empty()||(sep==' '&&extended(data)))return -4;
 auto d=dispatch();size_t pos=0,end=next_lf(data,pos);
 auto parse=[&](View line,Row& r){return scan_row(line,sep,d.skip,[&](Field f){r.push_back(decode(f));return true;});};
 Row names;int width=parse(row_at(data,0,end),names);
 if(width<=0)return -1;
 std::set<std::string> unique;
 for(auto& n:names)if(n.empty()||!unique.insert(n).second)return -1;
 if(!sink(names,true))return -5;
 if(end==data.size())return 0;
 pos=end+1;Row previous;bool first=true;
 constexpr size_t max_rows=8192,max_bytes=4*1024*1024;
 while(pos<data.size()){
  struct Batch {View data;unsigned char sep;Skip skip;std::vector<std::pair<size_t,size_t>> spans;std::vector<Row> rows;std::vector<int> result;};
  Batch b{data,sep,d.skip};size_t start=pos;
  while(pos<data.size()&&b.spans.size()<max_rows&&(b.spans.empty()||pos-start<max_bytes)){
   end=next_lf(data,pos);b.spans.emplace_back(pos,end);pos=end==data.size()?end:end+1;
  }
  b.rows.resize(b.spans.size());b.result.resize(b.spans.size());
  auto work=+[](size_t a,size_t z,void* context){auto& x=*static_cast<Batch*>(context);for(size_t k=a;k<z;++k){auto p=x.spans[k];auto& r=x.rows[k];x.result[k]=scan_row(row_at(x.data,p.first,p.second),x.sep,x.skip,[&](Field f){r.push_back(decode(f));return true;});}};
#if defined(NQSV_USE_COMPUTE)
  if(parallel&&b.spans.size()>=1024){if(nq_compute_parallel_for(0,b.spans.size(),256,work,&b))return -5;}else
#else
  (void)parallel;
#endif
  work(0,b.spans.size(),&b);
  for(size_t k=0;k<b.rows.size();++k){
   int n=b.result[k];if(n<0)return n;
   if(n>width||((first||sep!=' ')&&n!=width))return -1;
   auto& row=b.rows[k];
   if(n<width)row.insert(row.end(),previous.begin()+n,previous.end());
   if(!sink(row,false))return -5;
   previous=std::move(row);first=false;
  }
 }
 return 0;
}
struct TypedToken {std::string text;bool quoted=false;};
inline bool append_utf8(std::string& s,uint32_t n){
 if(n>0x10ffff||(n>=0xd800&&n<=0xdfff))return false;
 if(n<128)s+=static_cast<char>(n);
 else if(n<2048){s+=static_cast<char>(192|(n>>6));s+=static_cast<char>(128|(n&63));}
 else if(n<65536){s+=static_cast<char>(224|(n>>12));s+=static_cast<char>(128|((n>>6)&63));s+=static_cast<char>(128|(n&63));}
 else{s+=static_cast<char>(240|(n>>18));s+=static_cast<char>(128|((n>>12)&63));s+=static_cast<char>(128|((n>>6)&63));s+=static_cast<char>(128|(n&63));}
 return true;
}
inline bool hex4(View v,size_t& i,uint32_t& code){
 if(v.size()-i<4)return false;code=0;
 for(int k=0;k<4;++k){auto c=v[i++];int n=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;if(n<0)return false;code=code*16+static_cast<uint32_t>(n);}return true;
}
inline bool typed_tokens(View v,std::vector<TypedToken>& out){
 size_t i=0;auto space=[](char c){return c==' '||c=='\t';};
 while(i<v.size()){
  while(i<v.size()&&space(v[i]))++i;if(i==v.size())break;
  if(out.size()>=4096)return false;
  TypedToken t;
  if(v[i]=='"'){
   t.quoted=true;++i;bool closed=false;
   while(i<v.size()){
    unsigned char c=v[i++];if(c=='"'){closed=true;break;}
    if(c<32)return false;
    if(c=='\\'){
     if(i==v.size())return false;char e=v[i++];
     switch(e){case '"':case '\\':case '/':t.text+=e;break;case 'b':t.text+='\b';break;case 'f':t.text+='\f';break;case 'n':t.text+='\n';break;case 'r':t.text+='\r';break;case 't':t.text+='\t';break;
      case 'u':{uint32_t n;if(!hex4(v,i,n))return false;if(n>=0xd800&&n<=0xdbff){if(v.size()-i<6||v[i]!='\\'||v[i+1]!='u')return false;i+=2;uint32_t low;if(!hex4(v,i,low)||low<0xdc00||low>0xdfff)return false;n=0x10000+(n-0xd800)*1024+low-0xdc00;}if(!append_utf8(t.text,n))return false;break;}
      default:return false;
     }
    }else if(c>=128){--i;auto n=utf8(v,i);if(!n)return false;t.text.append(v.substr(i,n));i+=n;}
    else t.text+=static_cast<char>(c);
   }
   if(!closed||(i<v.size()&&!space(v[i])))return false;
  }else{
   size_t a=i;
   while(i<v.size()&&!space(v[i])){unsigned char c=v[i];if(c<32||c=='"'||c==','||c=='['||c==']'||c=='{'||c=='}'||c=='='||(c=='/'&&i+1<v.size()&&(v[i+1]=='/'||v[i+1]=='*')))return false;if(c>=128){auto n=utf8(v,i);if(!n)return false;i+=n;}else ++i;}
   t.text=std::string(v.substr(a,i-a));
  }
  out.push_back(std::move(t));
 }
 return true;
}
inline bool number_lex(View s){
 size_t i=0;auto digit=[](char c){return c>='0'&&c<='9';};if(i<s.size()&&s[i]=='-')++i;if(i==s.size()||!digit(s[i]))return false;
 if(s[i]=='0')++i;else while(i<s.size()&&digit(s[i]))++i;
 if(i<s.size()&&s[i]=='.'){++i;size_t a=i;while(i<s.size()&&digit(s[i]))++i;if(a==i)return false;}
 if(i<s.size()&&(s[i]=='e'||s[i]=='E')){++i;if(i<s.size()&&(s[i]=='+'||s[i]=='-'))++i;size_t a=i;while(i<s.size()&&digit(s[i]))++i;if(a==i)return false;}
 return i==s.size();
}
inline bool integer(View s,int64_t& n){
 if(s.empty()||!number_lex(s)||s.find_first_of(".eE")!=View::npos)return false;
 auto r=std::from_chars(s.data(),s.data()+s.size(),n);return r.ec==std::errc()&&r.ptr==s.data()+s.size()&&n>=-9007199254740991LL&&n<=9007199254740991LL;
}
enum class Kind{str,boolean,u8,u16,u32,i8,i16,i32,f32,f64};
inline bool integral(Kind k){return k>=Kind::u8&&k<=Kind::i32;}
inline bool range(Kind k,int64_t n){switch(k){case Kind::u8:return n>=0&&n<=255;case Kind::u16:return n>=0&&n<=65535;case Kind::u32:return n>=0&&n<=4294967295LL;case Kind::i8:return n>=-128&&n<=127;case Kind::i16:return n>=-32768&&n<=32767;case Kind::i32:return n>=-2147483648LL&&n<=2147483647LL;default:return false;}}
struct Value {std::string text;int64_t n=0;bool null=false;bool set=false;};
struct Column {std::string name;Kind kind;bool nullable=false,inherit=false,delta=false;Value def,previous;std::vector<Value> dict;};
inline bool value(const TypedToken& t,const Column& c,Value& v){
 v={};v.set=true;v.text=t.text;
 if(!t.quoted&&t.text=="null"){v.null=true;return c.nullable;}
 if(c.kind==Kind::str)return t.quoted||(t.text!="true"&&t.text!="false"&&!number_lex(t.text));
 if(t.quoted)return false;
 if(c.kind==Kind::boolean){if(t.text=="1"||t.text=="true"){v.n=1;v.text="true";return true;}if(t.text=="0"||t.text=="false"){v.n=0;v.text="false";return true;}return false;}
 if(integral(c.kind))return integer(t.text,v.n)&&range(c.kind,v.n);
 if(!number_lex(t.text))return false;
 double f=0;auto r=std::from_chars(t.text.data(),t.text.data()+t.text.size(),f,std::chars_format::general);if(r.ec!=std::errc()||r.ptr!=t.text.data()+t.text.size()||!std::isfinite(f))return false;
 if(c.kind==Kind::f32){float small=static_cast<float>(f);if(!std::isfinite(small))return false;char b[64];auto w=std::to_chars(b,b+sizeof(b),small,std::chars_format::general);if(w.ec!=std::errc())return false;v.text.assign(b,w.ptr);}
 return true;
}
// Typed schema, defaults, dictionaries, suffix inheritance and block reset.
// Sequential state is retained for deltas; rows are delivered to the sink once.
inline Result typed_materialize(View data,const Sink* sink=nullptr){
 const char* isa="typed-native";if(!extended(data))return {-4,0,isa};
 std::vector<Column> cols;std::vector<TypedToken> tokens;bool started=false,prior=false;uint64_t rows=0;size_t dict_total=0;
 auto find=[&](View n)->Column*{for(auto& c:cols)if(c.name==n)return &c;return nullptr;};
 size_t pos=0;
 while(pos<data.size()){
  size_t e=next_lf(data,pos);auto line=row_at(data,pos,e);pos=e==data.size()?e:e+1;
  if(line.size()>1048574)return {-2,0,isa};
  tokens.clear();if(!typed_tokens(line,tokens))return {-1,0,isa};
  if(tokens.empty()){if(cols.empty())return {-1,0,isa};continue;}
  auto& op=tokens[0];size_t n=tokens.size();
  if(cols.empty()){
   if(op.quoted||op.text!="@schema"||line.substr(0,7)!="@schema"||n<2||n>1025)return {-1,0,isa};
   for(size_t j=1;j<n;++j){auto& t=tokens[j];auto p=t.text.find(':');if(t.quoted||p==std::string::npos||!p)return {-1,0,isa};
    std::string name=t.text.substr(0,p),k=t.text.substr(p+1);bool nullable=!k.empty()&&k.back()=='?';if(nullable)k.pop_back();
    auto alpha=[](char x){return (x>='A'&&x<='Z')||(x>='a'&&x<='z')||x=='_';};
    if(!alpha(name.front())||!std::all_of(name.begin()+1,name.end(),[&](char x){return alpha(x)||(x>='0'&&x<='9')||x=='-';})||find(name))return {-1,0,isa};
    const char* kinds[]={"str","bool","u8","u16","u32","i8","i16","i32","f32","f64"};int ki=0;while(ki<10&&k!=kinds[ki])++ki;if(ki==10)return {-3,0,isa};
    cols.push_back({name,static_cast<Kind>(ki),nullable});
   }
   if(sink){Row names;for(auto& c:cols)names.push_back(c.name);if(!(*sink)(names,true))return {-5,0,isa};}continue;
  }
  if(!op.quoted&&!op.text.empty()&&op.text[0]=='@'){
   if(op.text=="@block"){if(n!=1)return {-1,0,isa};started=true;prior=false;continue;}
   if(started||n<2)return {-1,0,isa};
   if(op.text=="@inherit"||op.text=="@delta"){
    for(size_t j=1;j<n;++j){auto* c=find(tokens[j].text);if(tokens[j].quoted||!c)return {-1,0,isa};if(op.text=="@inherit"){if(c->inherit)return {-1,0,isa};c->inherit=true;}else{if(c->delta||!integral(c->kind))return {-1,0,isa};c->delta=true;}}
   }else if(op.text=="@default"||op.text=="@dict"){
    auto* c=find(tokens[1].text);if(tokens[1].quoted||!c||n<3)return {-1,0,isa};
    if(op.text=="@default"){if(n!=3||c->def.set||!value(tokens[2],*c,c->def))return {-1,0,isa};}
    else{if(c->kind!=Kind::str||!c->dict.empty()||n-2>4096-dict_total)return {-1,0,isa};for(size_t j=2;j<n;++j){Value v;if(!value(tokens[j],*c,v)||v.null)return {-1,0,isa};for(auto& old:c->dict)if(old.text==v.text)return {-1,0,isa};c->dict.push_back(std::move(v));++dict_total;}}
   }else return {-1,0,isa};continue;
  }
  started=true;if(n>cols.size())return {-1,0,isa};
  Row row;if(sink)row.reserve(cols.size());
  for(size_t j=0;j<cols.size();++j){auto& c=cols[j];Value v;
   if(j>=n||(!tokens[j].quoted&&tokens[j].text=="~")){
    if(prior&&c.inherit)v=c.previous;else if(c.def.set)v=c.def;else return {-1,0,isa};
   }else{
    auto& t=tokens[j];int64_t num=0;auto s=View(t.text);
    if(!t.quoted&&!c.dict.empty()&&s.size()>1&&s[0]=='$'&&integer(s.substr(1),num)&&num>=0){if(static_cast<uint64_t>(num)>=c.dict.size())return {-1,0,isa};v=c.dict[static_cast<size_t>(num)];}
    else if(!t.quoted&&c.delta&&s.size()>=3&&s[0]=='~'&&(s[1]=='+'||s[1]=='-')){
     if(!prior||c.previous.null||!integer(s.substr(2),num)||num<0)return {-1,0,isa};
     if(s[1]=='-')num=-num;num+=c.previous.n;if(!range(c.kind,num))return {-1,0,isa};v={std::to_string(num),num,false,true};
    }else if(!value(t,c,v))return {-1,0,isa};
   }
   c.previous=v;
   if(sink){if(v.null)return {-3,0,isa};row.push_back(v.text);}
  }
  if(sink&&!(*sink)(row,false))return {-5,0,isa};
  prior=true;++rows;
 }
 return cols.empty()?Result{-1,0,isa}:Result{0,rows,isa};
}
inline bool encode_cell(std::ostream& out,View v,unsigned char sep){
 if(v.find_first_of("\r\n")!=View::npos)return false;
 bool quote=v.empty()||v.find(static_cast<char>(sep))!=View::npos||v.find('"')!=View::npos;
 if(quote)out.put('"');for(char c:v){out.put(c);if(c=='"')out.put('"');}if(quote)out.put('"');return bool(out);
}
inline int convert_path(const std::filesystem::path& input,const std::filesystem::path& output,unsigned char from,unsigned char to,size_t bool_col,bool compact){
 if((from!=' '&&from!=','&&from!='\t')||(to!=' '&&to!=','&&to!='\t')||(compact&&to!=' '))return -1;
 std::error_code ec;if(std::filesystem::equivalent(input,output,ec)||input==output)return -1;
 Mapping m(input);if(!m.ok)return -5;
 bool typed=from==' '&&extended(m.bytes);if(typed&&(bool_col||to==' '))return -3;
 auto parent=output.parent_path();if(parent.empty())parent=".";
 std::random_device rng;std::filesystem::path dir;
 for(int i=0;i<16;++i){auto candidate=parent/(".nqsv-"+std::to_string(rng())+"-"+std::to_string(rng()));ec.clear();if(std::filesystem::create_directory(candidate,ec)){dir=candidate;break;}}
 if(dir.empty())return -5;
 struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code ec;std::filesystem::remove_all(p,ec);}} cleanup{dir};
 auto temp=dir/"output";std::ofstream out(temp,std::ios::binary);if(!out)return -5;
 Row previous;bool wrote=false;int sink_error=0;
 Sink sink=[&](const Row& raw,bool header){
  if(bool_col>raw.size()){sink_error=-1;return false;}
  Row row=raw;
  if(!header&&bool_col){auto& v=row[bool_col-1];bool truth;
   if(from==' '){if(v!="0"&&v!="1"){sink_error=-1;return false;}truth=v=="1";}
   else {if(v!="true"&&v!="false"){sink_error=-1;return false;}truth=v=="true";}
   v=to==' '?(truth?"1":"0"):(truth?"true":"false");
  }
  size_t limit=row.size();
  if(compact&&!header&&!previous.empty())while(limit>std::max<size_t>(1,bool_col)&&row[limit-1]==previous[limit-1])--limit;
  if(wrote)out.put('\n');wrote=true;
  for(size_t i=0;i<limit;++i){if(i)out.put(static_cast<char>(to));if(!encode_cell(out,row[i],to)){sink_error=-1;return false;}}
  if(!header)previous=std::move(row);return bool(out);
 };
 int status=typed?typed_materialize(m.bytes,&sink).status:materialize(m.bytes,from,sink);
 if(status)return sink_error?sink_error:status;
 out.flush();out.close();if(!out)return -5;
 std::filesystem::rename(temp,output,ec);return ec?-5:0;
}
struct Summary {int status=0;uint64_t rows=0,bytes=0;};
inline Summary checksum_path(const std::filesystem::path& path,unsigned char sep,bool parallel=true){
 Mapping m(path);if(!m.ok)return {-5,0,0};Summary s;
 Sink sink=[&](const Row& r,bool header){if(!header){++s.rows;for(const auto& f:r){if(f.size()>UINT64_MAX-s.bytes)return false;s.bytes+=f.size();}}return true;};
 s.status=sep==' '&&extended(m.bytes)?typed_materialize(m.bytes,&sink).status:materialize(m.bytes,sep,sink,parallel);return s;
}
inline Result validate_any_path(const std::filesystem::path& path,unsigned char sep){Mapping m(path);if(!m.ok)return {-5,0,"none"};return sep==' '&&extended(m.bytes)?typed_materialize(m.bytes):validate(m.bytes,sep);}
}
