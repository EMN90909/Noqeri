#include "noe.hpp"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace noe {
namespace {

bool unsignedInteger(TypeKind k) {
    return k==TypeKind::U8||k==TypeKind::U16||k==TypeKind::U32||
           k==TypeKind::U64||k==TypeKind::Usize;
}
bool supportedScalar(TypeKind k) {
    Type t;t.kind=k;
    return k==TypeKind::Bool||k==TypeKind::Float||k==TypeKind::String||
           k==TypeKind::Pointer||k==TypeKind::Slice||
           (t.isInteger()&&t.size()>0&&t.size()<=8);
}
bool isInterpolationCall(const std::string& name) {
    return name=="nq_internal_interp_join"||name=="nq_internal_interp_i64"||
           name=="nq_internal_interp_u64"||name=="nq_internal_interp_bool"||
           name=="nq_internal_interp_float";
}
bool isListRuntimeCall(const std::string& name) {
    return name=="nq_list_new"||name=="nq_list_append"||
           name=="nq_list_length"||name=="nq_list_close"||
           name=="nq_list_clone"||
           name=="nq_list_at"||name=="nq_list_set"||
           name=="nq_list_pop"||name=="nq_list_clear";
}
bool validListRuntimeCall(const NirInstruction& in) {
    if(in.text=="nq_list_new")return in.args.empty();
    if(in.text=="nq_list_append"||in.text=="nq_list_at")return in.args.size()==2;
    if(in.text=="nq_list_set")return in.args.size()==3;
    return in.args.size()==1;
}
std::string reg(Reg r) { return "r_" + std::to_string(r); }
std::string args(const NirInstruction& in,std::size_t index) {
    return index<in.args.size()?reg(in.args[index]):"UINT64_C(0)";
}
std::string quote(const std::string& s) {
    std::ostringstream out;out << '"';
    for(unsigned char ch:s){
        if(ch=='"'||ch=='\\')out << '\\' << static_cast<char>(ch);
        else if(ch>=32&&ch<=126)out << static_cast<char>(ch);
        else {out << '\\' << char('0'+(ch>>6)) << char('0'+((ch>>3)&7)) << char('0'+(ch&7));}
    }
    out << '"';return out.str();
}
// Keep each embedded fragment below MSVC's per-literal limit.  Adjacent C++
// literals are not sufficient here: MSVC diagnoses the individual token
// before concatenation.  The emitter writes the fragments in source order.
const char* runtimePrelude=R"C(
/* Portable C11 machine-code bridge. Generated from typed Noqeri NIR. */
#if !defined(_WIN32)
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#endif
#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#if NQ_NEED_MATH
#include <math.h>
#endif
#include <limits.h>
#include <stdalign.h>
#if NQ_NEED_CLOCK
#include <time.h>
#endif

#if NQ_NEED_LIST_RUNTIME
#if defined(_WIN32)
#include <windows.h>
#else
#include <pthread.h>
#endif
#endif

#if defined(__GNUC__) || defined(__clang__)
#define NQ_COLD_NORETURN __attribute__((cold, noreturn))
#define NQ_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define NQ_COLD_NORETURN
#define NQ_UNLIKELY(x) (x)
#endif

static void* nq_abi_ctx = NULL;
static int32_t (*nq_abi_write)(void*, const char*, size_t) = NULL;
)C";

const char* runtimeFreestandingPrelude=R"C(
/* Freestanding C11 machine-code bridge. Generated from typed Noqeri NIR. */
#define NOQERI_FREESTANDING 1
#include <stdint.h>
#include <stddef.h>
#include <limits.h>
#include <stdalign.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
#define NQ_COLD_NORETURN __attribute__((cold, noreturn))
#define NQ_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define NQ_COLD_NORETURN
#define NQ_UNLIKELY(x) (x)
#endif

static void* nq_abi_ctx = NULL;
static int32_t (*nq_abi_write)(void*, const char*, size_t) = NULL;
)C";

const char* runtimeFreestandingCore=R"C(
NQ_COLD_NORETURN static void nq_trap(void){
#if defined(__GNUC__) || defined(__clang__)
    __builtin_trap();
#else
    for(;;){}
#endif
}
#define nq_arithmetic_trap nq_trap
NQ_COLD_NORETURN static void nq_bounds_trap(uint64_t index, uint64_t length){
    (void)index; (void)length;
    nq_trap();
}
static inline uint64_t nq_narrow(uint64_t n,unsigned width,int is_signed){
    if(width>=64)return n;
    uint64_t mask=(UINT64_C(1)<<width)-UINT64_C(1);
    n &= mask;
    if(is_signed&&(n&(UINT64_C(1)<<(width-1))))n|=~mask;
    return n;
}
static inline uint64_t nq_div(uint64_t a,uint64_t b,int is_unsigned,int remainder){
    if(NQ_UNLIKELY(b==0))nq_arithmetic_trap();
    if(is_unsigned)return remainder?a%b:a/b;
    int64_t x=(int64_t)a,y=(int64_t)b;
    if(NQ_UNLIKELY(x==INT64_MIN&&y==-1))nq_arithmetic_trap();
    return (uint64_t)(remainder?x%y:x/y);
}
static inline uint64_t nq_concat(uint64_t left_bits,uint64_t right_bits){
    const char* left=(const char*)(uintptr_t)left_bits;
    const char* right=(const char*)(uintptr_t)right_bits;
    if(!left)left="";
    if(!right)right="";
    size_t left_len=strlen(left);
    size_t right_len=strlen(right);
    if(right_len>SIZE_MAX-left_len-1u)nq_trap();
    char* out=(char*)malloc(left_len+right_len+1u);
    if(!out)nq_trap();
    memcpy(out,left,left_len);
    memcpy(out+left_len,right,right_len);
    out[left_len+right_len]='\0';
    return (uint64_t)(uintptr_t)out;
}
static inline uint64_t nq_str_eq(uint64_t left_bits,uint64_t right_bits){
    const char* left=(const char*)(uintptr_t)left_bits;
    const char* right=(const char*)(uintptr_t)right_bits;
    if(!left||!right)return (uint64_t)(left==right);
    if(left==right)return 1u;
    size_t i=0;
    while(left[i]&&left[i]==right[i])++i;
    return (uint64_t)(left[i]==right[i]);
}


static inline void nq_fs_write(const char* s,size_t len){
    if(!nq_abi_write)nq_trap();
    if(len&&nq_abi_write(nq_abi_ctx,s,len)<0)nq_trap();
}
static inline void nq_print(uint64_t bits,int kind){
    char buf[96];
    size_t pos=sizeof(buf);
    buf[--pos]='\n';
    if(kind==0||kind==1){
        int neg=0;
        uint64_t v=bits;
        if(kind==0&&(int64_t)bits<0){neg=1;v=(uint64_t)(-(int64_t)bits);}
        if(v==0){buf[--pos]='0';}
        else{while(v){buf[--pos]=(char)('0'+(v%10u));v/=10u;}}
        if(neg)buf[--pos]='-';
        nq_fs_write(buf+pos,sizeof(buf)-pos);
    }else if(kind==2){
        if(bits)nq_fs_write("true\n",5);
        else nq_fs_write("false\n",6);
    }else if(kind==3){
        union{uint64_t u;double d;}u;
        u.u=bits;
        double d=u.d;
        if(d!=d){nq_fs_write("nan\n",4);return;}
        int neg=0;
        if(d<0.0){neg=1;d=-d;}
        if(d>1e18){nq_fs_write("inf\n",4);return;}
        uint64_t scaled=(uint64_t)(d*1000000.0+0.5);
        for(int i=0;i<6;++i){buf[--pos]=(char)('0'+(scaled%10u));scaled/=10u;}
        buf[--pos]='.';
        if(scaled==0){buf[--pos]='0';}
        else{while(scaled){buf[--pos]=(char)('0'+(scaled%10u));scaled/=10u;}}
        if(neg)buf[--pos]='-';
        nq_fs_write(buf+pos,sizeof(buf)-pos);
    }else if(kind==4){
        if(!bits)nq_trap();
        const char* s=(const char*)(uintptr_t)bits;
        size_t len=0;
        while(s[len])++len;
        nq_fs_write(s,len);
        nq_fs_write("\n",1);
    }else{
        nq_trap();
    }
}
)C";

const char* runtimeNetPrelude=R"C(
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/time.h>
#include <poll.h>
#include <unistd.h>
#endif

#if defined(_WIN32)
typedef SOCKET nq_socket_t;
typedef int nq_socklen_t;
#define NQ_INVALID_SOCKET INVALID_SOCKET
#define nq_socket_close closesocket
static int nq_socket_error(void){ return WSAGetLastError(); }
#else
typedef int nq_socket_t;
typedef socklen_t nq_socklen_t;
#define NQ_INVALID_SOCKET (-1)
#define nq_socket_close close
static int nq_socket_error(void){ return errno; }
#endif

#define NQ_HTTP_MAX_CLIENTS 128
#define NQ_HTTP_MAX_REQUEST (8u * 1024u * 1024u)
#define NQ_HTTP_MAX_HEADER (64u * 1024u)
#define NQ_WS_MAX_FRAME (1u * 1024u * 1024u)
#define NQ_WS_MAX_MESSAGE (8u * 1024u * 1024u)

typedef struct nq_http_client {
    nq_socket_t socket;
    char* request;
    size_t request_length;
    size_t header_length;
    size_t body_length;
    int websocket;
    char method[16];
    char path[2048];
    char header_value[4096];
    char websocket_text[NQ_WS_MAX_MESSAGE + 1u];
} nq_http_client;

static nq_http_client* nq_clients[NQ_HTTP_MAX_CLIENTS];

static nq_http_client* nq_find_client(uint64_t handle){
    nq_socket_t socket=(nq_socket_t)(uintptr_t)handle;
    for(size_t i=0;i<NQ_HTTP_MAX_CLIENTS;++i)
        if(nq_clients[i] && nq_clients[i]->socket==socket)return nq_clients[i];
    return NULL;
}

static int nq_send_all(nq_socket_t socket,const void* data,size_t length){
    const char* bytes=(const char*)data;
    size_t sent=0;
    while(sent<length){
        int flags=0;
#if defined(MSG_NOSIGNAL)
        flags=MSG_NOSIGNAL;
#endif
        int n=send(socket,bytes+sent,(int)((length-sent)>INT_MAX?INT_MAX:length-sent),flags);
        if(n<=0)return -1;
        sent+=(size_t)n;
    }
    return 0;
}

static int nq_recv_all(nq_socket_t socket,void* data,size_t length){
    char* bytes=(char*)data;
    size_t received=0;
    while(received<length){
        int n=recv(socket,bytes+received,(int)((length-received)>INT_MAX?INT_MAX:length-received),0);
        if(n<=0)return -1;
        received+=(size_t)n;
    }
    return 0;
}

static int nq_ascii_lower(int c){ return c>='A'&&c<='Z'?c+('a'-'A'):c; }
static int nq_ascii_equal(const char* a,size_t an,const char* b,size_t bn){
    if(an!=bn)return 0;
    for(size_t i=0;i<an;++i)if(nq_ascii_lower((unsigned char)a[i])!=nq_ascii_lower((unsigned char)b[i]))return 0;
    return 1;
}

static int nq_header_value(const char* request,size_t header_length,const char* name,char* output,size_t capacity){
    if(!request||!name||!output||capacity==0)return 0;
    output[0]='\0';
    const char* end=request+header_length;
    const char* line=strstr(request,"\r\n");
    if(!line)return 0;
    line+=2;
    while(line<end){
        const char* line_end=(const char*)memchr(line,'\r',(size_t)(end-line));
        if(!line_end||line_end+1>=end||line_end[1]!='\n')break;
        if(line_end==line)break;
        const char* colon=(const char*)memchr(line,':',(size_t)(line_end-line));
        if(colon && nq_ascii_equal(line,(size_t)(colon-line),name,strlen(name))){
            const char* value=colon+1;
            while(value<line_end && (*value==' '||*value=='\t'))++value;
            const char* value_end=line_end;
            while(value_end>value && (value_end[-1]==' '||value_end[-1]=='\t'))--value_end;
            size_t n=(size_t)(value_end-value);
            if(n>=capacity)n=capacity-1u;
            memcpy(output,value,n);output[n]='\0';return 1;
        }
        line=line_end+2;
    }
    return 0;
}

static size_t nq_header_count(const char* request,size_t header_length,const char* name){
    if(!request||!name)return 0;
    const char* end=request+header_length;
    const char* line=strstr(request,"\r\n");
    if(!line)return 0;
    line+=2;
    size_t count=0;
    while(line<end){
        const char* line_end=(const char*)memchr(line,'\r',(size_t)(end-line));
        if(!line_end||line_end+1>=end||line_end[1]!='\n'||line_end==line)break;
        const char* colon=(const char*)memchr(line,':',(size_t)(line_end-line));
        if(colon&&nq_ascii_equal(line,(size_t)(colon-line),name,strlen(name)))++count;
        line=line_end+2;
    }
    return count;
}

static int nq_contains_token(const char* value,const char* token){
    if(!value||!token)return 0;
    size_t token_length=strlen(token);
    const char* p=value;
    while(*p){
        while(*p==' '||*p=='\t'||*p==',')++p;
        const char* start=p;
        while(*p && *p!=',' && *p!=' ' && *p!='\t')++p;
        if(nq_ascii_equal(start,(size_t)(p-start),token,token_length))return 1;
    }
    return 0;
}

static void nq_client_release(nq_http_client* client){
    if(!client)return;
    for(size_t i=0;i<NQ_HTTP_MAX_CLIENTS;++i)if(nq_clients[i]==client){nq_clients[i]=NULL;break;}
    if(client->socket!=NQ_INVALID_SOCKET)nq_socket_close(client->socket);
    free(client->request);free(client);
}

static nq_http_client* nq_client_create(nq_socket_t socket){
    size_t slot=NQ_HTTP_MAX_CLIENTS;
    for(size_t i=0;i<NQ_HTTP_MAX_CLIENTS;++i)if(!nq_clients[i]){slot=i;break;}
    if(slot==NQ_HTTP_MAX_CLIENTS)return NULL;
    nq_http_client* client=(nq_http_client*)calloc(1,sizeof(*client));
    if(!client)return NULL;
    client->socket=socket;
    client->request=(char*)malloc(NQ_HTTP_MAX_REQUEST+1u);
    if(!client->request){free(client);return NULL;}
    nq_clients[slot]=client;return client;
}

static int nq_http_read_request(nq_http_client* client){
    size_t length=0,header_length=0,content_length=0;
    while(length<NQ_HTTP_MAX_REQUEST){
        int n=recv(client->socket,client->request+length,(int)((NQ_HTTP_MAX_REQUEST-length)>INT_MAX?INT_MAX:NQ_HTTP_MAX_REQUEST-length),0);
        if(n<=0)return -1;
        length+=(size_t)n;client->request[length]='\0';
        char* marker=strstr(client->request,"\r\n\r\n");
        if(!marker)continue;
        header_length=(size_t)(marker-client->request)+4u;
        if(header_length>NQ_HTTP_MAX_HEADER)return -1;
        if(nq_header_count(client->request,header_length,"Host")!=1u ||
           nq_header_count(client->request,header_length,"Content-Length")>1u ||
           nq_header_count(client->request,header_length,"Transfer-Encoding")>0u) return -1;
        char length_text[64];
        if(nq_header_value(client->request,header_length,"Content-Length",length_text,sizeof(length_text))){
            char* endptr=NULL;
            errno=0;
            unsigned long long parsed=strtoull(length_text,&endptr,10);
            if(errno!=0||!endptr||*endptr!='\0')return -1;
            content_length=(size_t)parsed;
            if((unsigned long long)content_length!=parsed)return -1;
        }
        if(content_length>NQ_HTTP_MAX_REQUEST-header_length)return -1;
        if(length<header_length+content_length)continue;
        break;
    }
    if(header_length==0||length<header_length+content_length)return -1;
    client->request_length=length;client->header_length=header_length;client->body_length=content_length;
    char version[16];
    if(sscanf(client->request,"%15s %2047s %15s",client->method,client->path,version)!=3 || strcmp(version,"HTTP/1.1")!=0)return -1;
    client->request[header_length+content_length]='\0';
    return 0;
}
)C";

const char* runtimeHttp=R"C(

static uint64_t httpServerListen(uint64_t address_bits,uint64_t port_bits){
#if defined(_WIN32)
    static int started=0;
    if(!started){WSADATA data;if(WSAStartup(MAKEWORD(2,2),&data)!=0)return UINT64_MAX;started=1;}
#endif
    if(port_bits==0||port_bits>65535u)return UINT64_MAX;
    nq_socket_t socket_fd=socket(AF_INET,SOCK_STREAM,0);
    if(socket_fd==NQ_INVALID_SOCKET)return UINT64_MAX;
    int yes=1;setsockopt(socket_fd,SOL_SOCKET,SO_REUSEADDR,(const char*)&yes,(nq_socklen_t)sizeof(yes));
    struct sockaddr_in address;memset(&address,0,sizeof(address));address.sin_family=AF_INET;address.sin_port=htons((uint16_t)port_bits);
    const char* address_text=(const char*)(uintptr_t)address_bits;
    if(!address_text||!address_text[0]||strcmp(address_text,"*")==0)address.sin_addr.s_addr=htonl(INADDR_ANY);
    else if(inet_pton(AF_INET,address_text,&address.sin_addr)!=1){nq_socket_close(socket_fd);return UINT64_MAX;}
    if(bind(socket_fd,(struct sockaddr*)&address,(nq_socklen_t)sizeof(address))!=0||listen(socket_fd,128)!=0){nq_socket_close(socket_fd);return UINT64_MAX;}
    return (uint64_t)(uintptr_t)socket_fd;
}

static uint64_t httpServerAccept(uint64_t server_bits){
    nq_socket_t server=(nq_socket_t)(uintptr_t)server_bits;
    struct sockaddr_storage peer;nq_socklen_t peer_length=(nq_socklen_t)sizeof(peer);
    nq_socket_t client_socket=accept(server,(struct sockaddr*)&peer,&peer_length);
    if(client_socket==NQ_INVALID_SOCKET)return UINT64_MAX;
    nq_http_client* client=nq_client_create(client_socket);
    if(!client||nq_http_read_request(client)!=0){nq_client_release(client);return UINT64_MAX;}
    return (uint64_t)(uintptr_t)client_socket;
}

static uint64_t httpServerAcceptStatic(uint64_t server_bits){
    nq_socket_t server=(nq_socket_t)(uintptr_t)server_bits;
    struct sockaddr_storage peer;nq_socklen_t peer_length=(nq_socklen_t)sizeof(peer);
    nq_socket_t client_socket=accept(server,(struct sockaddr*)&peer,&peer_length);
    if(client_socket==NQ_INVALID_SOCKET)return UINT64_MAX;
    nq_http_client* client=nq_client_create(client_socket);
    if(!client){nq_socket_close(client_socket);return UINT64_MAX-1u;}
    if(nq_http_read_request(client)!=0){nq_client_release(client);return UINT64_MAX-1u;}
    return (uint64_t)(uintptr_t)client_socket;
}

static uint64_t httpServerRequestMethod(uint64_t client_bits){
    nq_http_client* client=nq_find_client(client_bits);return client?(uint64_t)(uintptr_t)client->method:0;
}
static uint64_t httpServerRequestPath(uint64_t client_bits){
    nq_http_client* client=nq_find_client(client_bits);return client?(uint64_t)(uintptr_t)client->path:0;
}
static uint64_t httpServerRequestBody(uint64_t client_bits){
    nq_http_client* client=nq_find_client(client_bits);
    return client?(uint64_t)(uintptr_t)(client->request+client->header_length):0;
}
static uint64_t httpServerRequestHeader(uint64_t client_bits,uint64_t name_bits){
    nq_http_client* client=nq_find_client(client_bits);
    if(!client)return 0;
    if(!nq_header_value(client->request,client->header_length,(const char*)(uintptr_t)name_bits,client->header_value,sizeof(client->header_value)))return 0;
    return (uint64_t)(uintptr_t)client->header_value;
}

// Cooperative cancellation for an active HTTP handler. Never consumes data.
static uint64_t httpServerCancelled(uint64_t client_bits){
    nq_http_client* client=nq_find_client(client_bits);
    if(!client)return 1;
    char byte;
#if defined(_WIN32)
    fd_set reads,errors;FD_ZERO(&reads);FD_ZERO(&errors);
    FD_SET(client->socket,&reads);FD_SET(client->socket,&errors);
    struct timeval tv={0,0};
    int ready=select(0,&reads,NULL,&errors,&tv);
    if(ready==0)return 0;
    if(ready<0||FD_ISSET(client->socket,&errors))return 1;
    int n=recv(client->socket,&byte,1,MSG_PEEK);
    if(n<0){int e=WSAGetLastError();return e!=WSAEWOULDBLOCK&&e!=WSAEINTR;}
#else
    struct pollfd p={client->socket,POLLIN,0};
    int ready=poll(&p,1,0);
    if(ready==0)return 0;
    if(ready<0)return errno!=EINTR;
    if(p.revents&(POLLERR|POLLHUP|POLLNVAL))return 1;
    if(!(p.revents&POLLIN))return 0;
    int n=recv(client->socket,&byte,1,MSG_PEEK|MSG_DONTWAIT);
    if(n<0)return errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR;
#endif
    return n==0;
}
static uint64_t httpServerAbortRequest(uint64_t client_bits){
    nq_http_client* client=nq_find_client(client_bits);
    if(!client)return 0;
    nq_client_release(client);return 1;
}

static const char* nq_status_reason(int status){
    switch(status){case 200:return "OK";case 201:return "Created";case 202:return "Accepted";case 204:return "No Content";case 301:return "Moved Permanently";case 303:return "See Other";case 400:return "Bad Request";case 401:return "Unauthorized";case 403:return "Forbidden";case 404:return "Not Found";case 405:return "Method Not Allowed";case 500:return "Internal Server Error";case 101:return "Switching Protocols";default:return "Noqeri Response";}
}

static uint64_t nq_http_respond_bytes(uint64_t client_bits,uint64_t status_bits,uint64_t content_type_bits,uint64_t cache_bits,uint64_t location_bits,const void* body,size_t body_length){
    nq_http_client* client=nq_find_client(client_bits);if(!client||client->websocket)return UINT64_MAX;
    int status=(int)status_bits;const char* type=(const char*)(uintptr_t)content_type_bits;
    const char* cache=(const char*)(uintptr_t)cache_bits;
    const char* location=(const char*)(uintptr_t)location_bits;
    if(!cache||!cache[0])cache="no-store";
    if(!location)location="";
    if(status<100||status>599||!type||strchr(type,'\r')||strchr(type,'\n')||strchr(cache,'\r')||strchr(cache,'\n')||strchr(location,'\r')||strchr(location,'\n')){status=500;type="text/plain";cache="no-store";location="";body="";body_length=0;}
    if(!body){body="";body_length=0;}
    char header[4096];
    int n=snprintf(header,sizeof(header),"HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: %s\r\n%s%s%sConnection: close\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\n\r\n",status,nq_status_reason(status),type,body_length,cache,location[0]?"Location: ":"",location[0]?location:"",location[0]?"\r\n":"");
    if(n<=0||(size_t)n>=sizeof(header)||nq_send_all(client->socket,header,(size_t)n)!=0||(strcmp(client->method,"HEAD")!=0&&nq_send_all(client->socket,body,body_length)!=0)){nq_client_release(client);return UINT64_MAX;}
    nq_client_release(client);return 0;
}

static uint64_t httpServerRespondTyped(uint64_t client_bits,uint64_t status_bits,uint64_t content_type_bits,uint64_t body_bits){
    const char* body=(const char*)(uintptr_t)body_bits;
    return nq_http_respond_bytes(client_bits,status_bits,content_type_bits,0,0,body,body?strlen(body):0);
}
static uint64_t httpServerRespond(uint64_t client_bits,uint64_t status_bits,uint64_t content_type_bits,uint64_t body_bits,uint64_t cache_bits,uint64_t location_bits){
    const char* body=(const char*)(uintptr_t)body_bits;
    return nq_http_respond_bytes(client_bits,status_bits,content_type_bits,cache_bits,location_bits,body,body?strlen(body):0);
}

// Bounded static assets: base64 is a source-safe encoding, never a wire encoding.
static int nq_asset_digit(unsigned char c){
    if(c>='A'&&c<='Z')return c-'A';
    if(c>='a'&&c<='z')return c-'a'+26;
    if(c>='0'&&c<='9')return c-'0'+52;
    if(c=='+')return 62;if(c=='/')return 63;return -1;
}
static uint64_t httpServerRespondBase64(uint64_t client_bits,uint64_t status_bits,uint64_t type_bits,uint64_t encoded_bits){
    nq_http_client* client=nq_find_client(client_bits);
    if(!client||client->websocket)return UINT64_MAX;
    const char* input=(const char*)(uintptr_t)encoded_bits;
    const size_t max_encoded=32u*1024u*1024u;
    size_t n=input?strlen(input):0;
    if(!input||n>max_encoded||n%4u!=0u){nq_client_release(client);return UINT64_MAX;}
    unsigned char* output=(unsigned char*)malloc(n/4u*3u+1u);
    if(!output){nq_client_release(client);return UINT64_MAX;}
    size_t used=0;
    for(size_t i=0;i<n;i+=4u){
        int a=nq_asset_digit(input[i]),b=nq_asset_digit(input[i+1]);
        int c=nq_asset_digit(input[i+2]),d=nq_asset_digit(input[i+3]);
        int last=(i+4u==n);
        if(a<0||b<0||(!last&&(c<0||d<0))||
           (c<0&&(input[i+2]!='='||input[i+3]!='='||(b&15)!=0))||
           (c>=0&&d<0&&(input[i+3]!='='||(c&3)!=0))){
            free(output);nq_client_release(client);return UINT64_MAX;
        }
        output[used++]=(unsigned char)((a<<2)|(b>>4));
        if(c>=0){output[used++]=(unsigned char)((b<<4)|(c>>2));
            if(d>=0)output[used++]=(unsigned char)((c<<6)|d);}
    }
    uint64_t result=nq_http_respond_bytes(client_bits,status_bits,type_bits,0,0,output,used);
    free(output);return result;
}
static uint64_t httpServerReadMethod(uint64_t client_bits){
    nq_http_client* client=nq_find_client(client_bits);
    return client&&(strcmp(client->method,"GET")==0||strcmp(client->method,"HEAD")==0);
}
static uint64_t httpServerRouteMatches(uint64_t client_bits,uint64_t path_bits){
    nq_http_client* client=nq_find_client(client_bits);
    const char* path=(const char*)(uintptr_t)path_bits;
    if(!client||!path)return 0;
    size_t n=strcspn(client->path,"?");
    return strlen(path)==n&&memcmp(client->path,path,n)==0;
}

static uint64_t httpServerRedirectStatic(uint64_t client_bits,uint64_t location_bits){
    nq_http_client* client=nq_find_client(client_bits);
    const char* location=(const char*)(uintptr_t)location_bits;
    if(!client||client->websocket)return UINT64_MAX;
    if(!location||location[0]!='/'||location[1]=='/'||strchr(location,'\r')||strchr(location,'\n')||strchr(location,'\\')){
        nq_client_release(client);return UINT64_MAX;
    }
    char header[4096];
    int n=snprintf(header,sizeof(header),"HTTP/1.1 308 Permanent Redirect\r\nLocation: %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",location);
    int ok=n>0&&(size_t)n<sizeof(header)&&nq_send_all(client->socket,header,(size_t)n)==0;
    nq_client_release(client);return ok?0:UINT64_MAX;
}

static uint64_t httpServerClose(uint64_t handle_bits){
    nq_socket_t server=(nq_socket_t)(uintptr_t)handle_bits;
    for(size_t i=0;i<NQ_HTTP_MAX_CLIENTS;++i)if(nq_clients[i])nq_client_release(nq_clients[i]);
    if(server!=NQ_INVALID_SOCKET)nq_socket_close(server);
    return 0;
}
)C";

const char* runtimeWebsocket=R"C(

static uint32_t nq_rotl32(uint32_t value,unsigned shift){return (value<<shift)|(value>>(32u-shift));}
static void nq_sha1(const unsigned char* input,size_t length,unsigned char output[20]){
    uint32_t h0=0x67452301u,h1=0xefcdab89u,h2=0x98badcfeu,h3=0x10325476u,h4=0xc3d2e1f0u;
    unsigned char block[128];size_t total=length+1u+8u;size_t padded=(total+63u)&~63u;memset(block,0,sizeof(block));
    if(padded>sizeof(block))return;memcpy(block,input,length);block[length]=0x80u;uint64_t bits=(uint64_t)length*8u;
    for(unsigned i=0;i<8;++i)block[padded-1u-i]=(unsigned char)(bits>>(8u*i));
    for(size_t offset=0;offset<padded;offset+=64){uint32_t w[80];for(unsigned i=0;i<16;++i)w[i]=((uint32_t)block[offset+i*4]<<24)|((uint32_t)block[offset+i*4+1]<<16)|((uint32_t)block[offset+i*4+2]<<8)|block[offset+i*4+3];for(unsigned i=16;i<80;++i)w[i]=nq_rotl32(w[i-3]^w[i-8]^w[i-14]^w[i-16],1);uint32_t a=h0,b=h1,c=h2,d=h3,e=h4;for(unsigned i=0;i<80;++i){uint32_t f,k;if(i<20){f=(b&c)|((~b)&d);k=0x5a827999u;}else if(i<40){f=b^c^d;k=0x6ed9eba1u;}else if(i<60){f=(b&c)|(b&d)|(c&d);k=0x8f1bbcdcu;}else{f=b^c^d;k=0xca62c1d6u;}uint32_t t=nq_rotl32(a,5)+f+e+k+w[i];e=d;d=c;c=nq_rotl32(b,30);b=a;a=t;}h0+=a;h1+=b;h2+=c;h3+=d;h4+=e;}
    uint32_t h[5]={h0,h1,h2,h3,h4};for(unsigned i=0;i<5;++i)for(unsigned j=0;j<4;++j)output[i*4+j]=(unsigned char)(h[i]>>(24u-8u*j));
}
static size_t nq_base64(const unsigned char* input,size_t length,char* output,size_t capacity){
    static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";size_t out=0;
    for(size_t i=0;i<length;i+=3){uint32_t value=(uint32_t)input[i]<<16;if(i+1<length)value|=(uint32_t)input[i+1]<<8;if(i+2<length)value|=input[i+2];if(out+4>=capacity)return 0;output[out++]=alphabet[(value>>18)&63];output[out++]=alphabet[(value>>12)&63];output[out++]=(i+1<length)?alphabet[(value>>6)&63]:'=';output[out++]=(i+2<length)?alphabet[value&63]:'=';}output[out]='\0';return out;
}

static uint64_t websocketUpgrade(uint64_t client_bits,uint64_t path_bits,uint64_t protocol_bits){
    nq_http_client* client=nq_find_client(client_bits);const char* path=(const char*)(uintptr_t)path_bits;const char* protocol=(const char*)(uintptr_t)protocol_bits;
    if(!client||!path||strcmp(client->path,path)!=0)return UINT64_MAX;
    char upgrade[64],connection[128],key[256],offered_protocol[256];if(!nq_header_value(client->request,client->header_length,"Upgrade",upgrade,sizeof(upgrade))||!nq_contains_token(upgrade,"websocket"))return UINT64_MAX;if(!nq_header_value(client->request,client->header_length,"Connection",connection,sizeof(connection))||!nq_contains_token(connection,"Upgrade"))return UINT64_MAX;if(!nq_header_value(client->request,client->header_length,"Sec-WebSocket-Key",key,sizeof(key))||strlen(key)!=24u)return UINT64_MAX;if(protocol&&protocol[0]&&(!nq_header_value(client->request,client->header_length,"Sec-WebSocket-Protocol",offered_protocol,sizeof(offered_protocol))||!nq_contains_token(offered_protocol,protocol)))return UINT64_MAX;
    char source[512],accept[64];int source_length=snprintf(source,sizeof(source),"%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11",key);unsigned char digest[20];if(source_length<=0||(size_t)source_length>=sizeof(source))return UINT64_MAX;nq_sha1((const unsigned char*)source,(size_t)source_length,digest);if(!nq_base64(digest,sizeof(digest),accept,sizeof(accept)))return UINT64_MAX;
    char response[1024];int n=snprintf(response,sizeof(response),"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n%s%s\r\n",accept,(protocol&&protocol[0])?"Sec-WebSocket-Protocol: ":"",(protocol&&protocol[0])?protocol:"");if(n<=0||(size_t)n>=sizeof(response)||nq_send_all(client->socket,response,(size_t)n)!=0)return UINT64_MAX;
    client->websocket=1;return client_bits;
}

static uint64_t websocketSendText(uint64_t socket_bits,uint64_t text_bits){
    nq_http_client* client=nq_find_client(socket_bits);const char* text=(const char*)(uintptr_t)text_bits;if(!client||!client->websocket||!text)return UINT64_MAX;size_t length=strlen(text);if(length>NQ_HTTP_MAX_REQUEST)return UINT64_MAX;unsigned char header[10];size_t header_length=0;header[header_length++]=0x81u;if(length<126u)header[header_length++]=(unsigned char)length;else if(length<=65535u){header[header_length++]=126u;header[header_length++]=(unsigned char)(length>>8);header[header_length++]=(unsigned char)length;}else{header[header_length++]=127u;for(int i=7;i>=0;--i)header[header_length++]=(unsigned char)(length>>(8*i));}if(nq_send_all(client->socket,header,header_length)!=0||nq_send_all(client->socket,text,length)!=0)return UINT64_MAX;return 0;
}

static uint64_t websocketReceiveText(uint64_t socket_bits){
    nq_http_client* client=nq_find_client(socket_bits);if(!client||!client->websocket)return 0;size_t message_length=0;int started=0;
    for(;;){unsigned char header[2];if(nq_recv_all(client->socket,header,2)!=0)return 0;int final=(header[0]&0x80u)!=0;unsigned opcode=header[0]&0x0fu;int masked=(header[1]&0x80u)!=0;uint64_t length=header[1]&0x7fu;if(length==126u){unsigned char ext[2];if(nq_recv_all(client->socket,ext,2)!=0)return 0;length=((uint64_t)ext[0]<<8)|ext[1];}else if(length==127u){unsigned char ext[8];if(nq_recv_all(client->socket,ext,8)!=0)return 0;length=0;for(unsigned i=0;i<8;++i)length=(length<<8)|ext[i];}if(!masked||length>NQ_WS_MAX_MESSAGE)return 0;int control=opcode>=8u;if(control&&(!final||length>125u))return 0;unsigned char mask[4];if(nq_recv_all(client->socket,mask,4)!=0)return 0;unsigned char* payload=(unsigned char*)malloc((size_t)length+1u);if(!payload)return 0;if(nq_recv_all(client->socket,payload,(size_t)length)!=0){free(payload);return 0;}for(size_t i=0;i<(size_t)length;++i)payload[i]^=mask[i%4u];if(opcode==9u){unsigned char pong[2]={0x8au,(unsigned char)length};if(nq_send_all(client->socket,pong,2)!=0||nq_send_all(client->socket,payload,(size_t)length)!=0){free(payload);return 0;}free(payload);continue;}if(opcode==8u){free(payload);return 0;}if(length>NQ_WS_MAX_FRAME){free(payload);return 0;}if(opcode==1u){if(started){free(payload);return 0;}started=1;}else if(opcode!=0u){free(payload);return 0;}if(message_length+(size_t)length>NQ_WS_MAX_MESSAGE){free(payload);return 0;}memcpy(client->websocket_text+message_length,payload,(size_t)length);message_length+=(size_t)length;free(payload);if(final){if(!started){return 0;}client->websocket_text[message_length]='\0';return (uint64_t)(uintptr_t)client->websocket_text;}}
}

static uint64_t websocketClose(uint64_t socket_bits,uint64_t code_bits,uint64_t reason_bits){
    nq_http_client* client=nq_find_client(socket_bits);if(!client||!client->websocket)return UINT64_MAX;int code=(int)code_bits;const char* reason=(const char*)(uintptr_t)reason_bits;if(code<1000||code>4999)code=1000;size_t reason_length=reason?strlen(reason):0;if(reason_length>123u)reason_length=123u;unsigned char header[2]={0x88u,(unsigned char)(2u+reason_length)};unsigned char* payload=(unsigned char*)malloc(2u+reason_length);if(!payload){nq_client_release(client);return UINT64_MAX;}payload[0]=(unsigned char)(code>>8);payload[1]=(unsigned char)code;if(reason_length)memcpy(payload+2,reason,reason_length);nq_send_all(client->socket,header,2);nq_send_all(client->socket,payload,2u+reason_length);free(payload);nq_client_release(client);return 0;
}
)C";

const char* runtimeCore=R"C(

#if NQ_NEED_LIST_RUNTIME
/* The compiler-managed list ABI stores scalar NIR values as raw 64-bit bits.
 * Handles are generation-checked slots rather than process-lifetime pointers.
 * This bounds descriptor memory, makes close/reuse deterministic, and keeps
 * concurrent list operations serialized across the generated C11 program. */
#define NQ_LIST_MAX_ELEMENTS 1048576u
#define NQ_LIST_SLOT_COUNT 4096u
typedef struct nq_list_slot {
    uint64_t* values;
    size_t length;
    size_t capacity;
    uint32_t generation;
    int live;
} nq_list_slot;
static nq_list_slot nq_list_slots[NQ_LIST_SLOT_COUNT];
#if defined(_WIN32)
static SRWLOCK nq_list_mutex=SRWLOCK_INIT;
static void nq_list_lock(void){AcquireSRWLockExclusive(&nq_list_mutex);}
static void nq_list_unlock(void){ReleaseSRWLockExclusive(&nq_list_mutex);}
#else
static pthread_mutex_t nq_list_mutex=PTHREAD_MUTEX_INITIALIZER;
static void nq_list_lock(void){(void)pthread_mutex_lock(&nq_list_mutex);}
static void nq_list_unlock(void){(void)pthread_mutex_unlock(&nq_list_mutex);}
#endif
static nq_list_slot* nq_list_handle(uint64_t bits){
    const uint32_t index=(uint32_t)(bits&UINT64_C(0xffffffff));
    const uint32_t generation=(uint32_t)(bits>>32);
    if(index==0||index>NQ_LIST_SLOT_COUNT)abort();
    nq_list_slot* slot=&nq_list_slots[index-1u];
    if(!slot->live||slot->generation!=generation)abort();
    return slot;
}
static uint64_t nq_list_new(void){
    nq_list_lock();
    for(uint32_t i=0;i<NQ_LIST_SLOT_COUNT;++i){
        nq_list_slot* slot=&nq_list_slots[i];
        if(slot->live)continue;
        if(++slot->generation==0)slot->generation=1;
        slot->values=NULL;slot->length=0;slot->capacity=0;slot->live=1;
        const uint64_t handle=((uint64_t)slot->generation<<32)|(uint64_t)(i+1u);
        nq_list_unlock();
        return handle;
    }
    nq_list_unlock();
    abort();
}
static uint64_t nq_list_append(uint64_t bits,uint64_t value){
    nq_list_lock();nq_list_slot* list=nq_list_handle(bits);
    if(list->length==NQ_LIST_MAX_ELEMENTS)abort();
    if(list->length==list->capacity){
        size_t capacity=list->capacity?list->capacity*2u:4u;
        if(capacity<list->capacity||capacity>NQ_LIST_MAX_ELEMENTS)capacity=NQ_LIST_MAX_ELEMENTS;
        uint64_t* values=(uint64_t*)realloc(list->values,capacity*sizeof(*values));
        if(!values)abort();
        list->values=values;list->capacity=capacity;
    }
    list->values[list->length++]=value;nq_list_unlock();return UINT64_C(0);
}
static uint64_t nq_list_clone(uint64_t bits){
    nq_list_lock();nq_list_slot* source=nq_list_handle(bits);
    for(uint32_t i=0;i<NQ_LIST_SLOT_COUNT;++i){
        nq_list_slot* target=&nq_list_slots[i];
        if(target->live)continue;
        if(++target->generation==0)target->generation=1;
        target->length=source->length;target->capacity=source->length;target->live=1;
        target->values=NULL;
        if(source->length){
            target->values=(uint64_t*)malloc(source->length*sizeof(*target->values));
            if(!target->values){target->live=0;nq_list_unlock();abort();}
            memcpy(target->values,source->values,source->length*sizeof(*target->values));
        }
        const uint64_t handle=((uint64_t)target->generation<<32)|(uint64_t)(i+1u);
        nq_list_unlock();return handle;
    }
    nq_list_unlock();abort();
}
static uint64_t nq_list_length(uint64_t bits){nq_list_lock();const uint64_t n=(uint64_t)nq_list_handle(bits)->length;nq_list_unlock();return n;}
static uint64_t nq_list_at(uint64_t bits,uint64_t index){
    nq_list_lock();nq_list_slot* list=nq_list_handle(bits);if(index>=list->length)abort();const uint64_t value=list->values[index];nq_list_unlock();return value;
}
static uint64_t nq_list_set(uint64_t bits,uint64_t index,uint64_t value){
    nq_list_lock();nq_list_slot* list=nq_list_handle(bits);if(index>=list->length)abort();list->values[index]=value;nq_list_unlock();return value;
}
static uint64_t nq_list_pop(uint64_t bits){
    nq_list_lock();nq_list_slot* list=nq_list_handle(bits);if(list->length==0)abort();const uint64_t value=list->values[--list->length];nq_list_unlock();return value;
}
static uint64_t nq_list_clear(uint64_t bits){nq_list_lock();nq_list_handle(bits)->length=0;nq_list_unlock();return UINT64_C(0);}
static uint64_t nq_list_close(uint64_t bits){
    if(bits==0)return UINT64_C(0);
    nq_list_lock();nq_list_slot* list=nq_list_handle(bits);free(list->values);list->values=NULL;list->length=0;list->capacity=0;list->live=0;nq_list_unlock();return UINT64_C(0);
}
#endif

#if NQ_NEED_CLOCK
static inline uint64_t nq_clock_millis(void){
#if defined(_WIN32)
    /* GetTickCount64 is monotonic and is not affected by wall-clock changes. */
    return (uint64_t)GetTickCount64();
#elif defined(CLOCK_MONOTONIC)
    struct timespec ts;
    /* A clock failure is explicit: never silently substitute wall time. */
    if(clock_gettime(CLOCK_MONOTONIC,&ts)!=0)abort();
    return (uint64_t)ts.tv_sec*UINT64_C(1000)+(uint64_t)(ts.tv_nsec/1000000L);
#else
    /* C11 has no portable monotonic clock. Fail closed on targets that do not
       expose one rather than falling back to an adjustable wall clock. */
    abort();
#endif
}
#endif
static inline uint64_t nq_bits(double x){uint64_t b=0;memcpy(&b,&x,sizeof b);return b;}
static inline double nq_double(uint64_t b){double x=0;memcpy(&x,&b,sizeof x);return x;}
NQ_COLD_NORETURN static void nq_trap(void){abort();}
NQ_COLD_NORETURN static void nq_arithmetic_trap(void){raise(SIGFPE);abort();}
/* Hosted strings currently have process lifetime. Keep ownership explicit so
 * the generated executable can release them at exit. The allocation list is
 * serialized for Swarm callers; freestanding string operations are separate. */
struct nq_string_block { struct nq_string_block* next; char data[]; };
static struct nq_string_block* nq_strings=NULL;
static int nq_strings_registered=0;
#if defined(_MSC_VER)
#include <windows.h>
static volatile LONG nq_strings_guard=0;
static void nq_string_lock(void){while(InterlockedExchange(&nq_strings_guard,1)){}}
static void nq_string_unlock(void){InterlockedExchange(&nq_strings_guard,0);}
#else
static unsigned nq_strings_guard=0;
static void nq_string_lock(void){while(__atomic_exchange_n(&nq_strings_guard,1,__ATOMIC_ACQUIRE)){}}
static void nq_string_unlock(void){__atomic_store_n(&nq_strings_guard,0,__ATOMIC_RELEASE);}
#endif
static void nq_string_cleanup(void){
    nq_string_lock();
    struct nq_string_block* p=nq_strings;
    nq_strings=NULL;
    while(p){struct nq_string_block* next=p->next;free(p);p=next;}
    nq_string_unlock();
}
static char* nq_string_alloc(size_t n){
    if(n>SIZE_MAX-sizeof(struct nq_string_block))nq_trap();
    struct nq_string_block* p=(struct nq_string_block*)malloc(sizeof(*p)+n);
    if(!p)nq_trap();
    nq_string_lock();
    if(!nq_strings_registered){
        if(atexit(nq_string_cleanup)!=0){nq_string_unlock();free(p);nq_trap();}
        nq_strings_registered=1;
    }
    p->next=nq_strings;nq_strings=p;
    nq_string_unlock();
    return p->data;
}
static inline uint64_t nq_concat(uint64_t left_bits,uint64_t right_bits){
    const char* left=(const char*)(uintptr_t)left_bits;
    const char* right=(const char*)(uintptr_t)right_bits;
    if(!left)left="";
    if(!right)right="";
    size_t left_len=strlen(left);
    size_t right_len=strlen(right);
    if(right_len>SIZE_MAX-left_len-1u)nq_trap();
    char* out=nq_string_alloc(left_len+right_len+1u);
    memcpy(out,left,left_len);
    memcpy(out+left_len,right,right_len);
    out[left_len+right_len]='\0';
    return (uint64_t)(uintptr_t)out;
}
static inline uint64_t nq_interp_join(uint64_t a,uint64_t b){
    const char* x=(const char*)(uintptr_t)a;const char* y=(const char*)(uintptr_t)b;
    if(!x||!y)nq_trap();
    size_t nx=strlen(x),ny=strlen(y);
    if(nx>1048576u||ny>1048576u-nx)nq_trap();
    return nq_concat(a,b);
}
static inline uint64_t nq_interp_format(uint64_t v,int kind){
    if(kind==2)return (uint64_t)(uintptr_t)(v?"true":"false");
    char buf[512];int n;
    if(kind==0)n=snprintf(buf,sizeof(buf),"%" PRId64,(int64_t)v);
    else if(kind==1)n=snprintf(buf,sizeof(buf),"%" PRIu64,v);
    else if(kind==3)n=snprintf(buf,sizeof(buf),"%.6f",nq_double(v));
    else nq_trap();
    if(n<0||(size_t)n>=sizeof(buf))nq_trap();
    char* out=nq_string_alloc((size_t)n+1);
    memcpy(out,buf,(size_t)n+1);
    return (uint64_t)(uintptr_t)out;
}
static inline uint64_t nq_str_eq(uint64_t left_bits,uint64_t right_bits){
    const char* left=(const char*)(uintptr_t)left_bits;
    const char* right=(const char*)(uintptr_t)right_bits;
    if(!left||!right)return (uint64_t)(left==right);
    if(left==right)return 1u;
    size_t i=0;
    while(left[i]&&left[i]==right[i])++i;
    return (uint64_t)(left[i]==right[i]);
}

NQ_COLD_NORETURN static void nq_bounds_trap(uint64_t index, uint64_t length){
    char buf[128];
    int n = snprintf(buf, sizeof(buf), "NQR-R4000: runtime error: index out of bounds: index=%" PRIu64 ", length=%" PRIu64 "\n", index, length);
    if (nq_abi_write && n > 0) {
        nq_abi_write(nq_abi_ctx, buf, (size_t)n);
    } else if (n > 0) {
        fwrite(buf, 1, (size_t)n, stderr);
        fflush(stderr);
    }
    exit(1);
}
static inline uint64_t nq_narrow(uint64_t n,unsigned width,int is_signed){
    if(width>=64)return n;
    uint64_t mask=(UINT64_C(1)<<width)-UINT64_C(1);
    n &= mask;
    if(is_signed&&(n&(UINT64_C(1)<<(width-1))))n|=~mask;
    return n;
}
#if NQ_NEED_MATH
static inline uint64_t nq_from_float(uint64_t bits,unsigned width,int is_unsigned){
    double d=nq_double(bits);
    if(NQ_UNLIKELY(!isfinite(d)))nq_trap();
    double value=trunc(d);
    double upper=ldexp(1.0,is_unsigned?(int)width:(int)width-1);
    double lower=is_unsigned?0.0:-ldexp(1.0,(int)width-1);
    if(NQ_UNLIKELY(value<lower||value>=upper))nq_trap();
    if(is_unsigned)return nq_narrow((uint64_t)value,width,0);
    return nq_narrow((uint64_t)(int64_t)value,width,1);
}
#endif
static inline uint64_t nq_div(uint64_t a,uint64_t b,int is_unsigned,int remainder){
    if(NQ_UNLIKELY(b==0))nq_arithmetic_trap();
    if(is_unsigned)return remainder?a%b:a/b;
    int64_t x=(int64_t)a,y=(int64_t)b;
    if(NQ_UNLIKELY(x==INT64_MIN&&y==-1))nq_arithmetic_trap();
    return (uint64_t)(remainder?x%y:x/y);
}
static void nq_print(uint64_t bits,int kind){
    // snprintf reports the required length even on truncation. Never read
    // beyond a fixed formatting buffer; string output can be arbitrarily long.
    if(kind==4){
        if(!bits)nq_trap();
        const char* s=(const char*)(uintptr_t)bits;
        size_t n=strlen(s);
        if(nq_abi_write){nq_abi_write(nq_abi_ctx,s,n);nq_abi_write(nq_abi_ctx,"\n",1);}
        else {fwrite(s,1,n,stdout);fwrite("\n",1,1,stdout);}
        return;
    }
    char buf[512];
    int len=0;
    switch(kind){
      case 0:len=snprintf(buf,sizeof(buf),"%" PRId64 "\n",(int64_t)bits);break;
      case 1:len=snprintf(buf,sizeof(buf),"%" PRIu64 "\n",bits);break;
      case 2:len=snprintf(buf,sizeof(buf),"%s\n",bits?"true":"false");break;
      case 3:len=snprintf(buf,sizeof(buf),"%.6f\n",nq_double(bits));break;
      case 4:if(!bits)nq_trap();len=snprintf(buf,sizeof(buf),"%s\n",(const char*)(uintptr_t)bits);break;
      default:nq_trap();
    }
    if(len<0||(size_t)len>=sizeof(buf))nq_trap();
    if(nq_abi_write&&len>0){
        nq_abi_write(nq_abi_ctx,buf,(size_t)len);
    }else if(len>0){
        fwrite(buf,1,(size_t)len,stdout);
    }
}
static inline uint64_t textEquals(uint64_t left_bits,uint64_t right_bits){
    return nq_str_eq(left_bits,right_bits);
}
static inline uint64_t intToString(uint64_t value){
    char buffer[64];
    int n=snprintf(buffer,sizeof(buffer),"%" PRId64,(int64_t)value);
    if(n<=0||(size_t)n>=sizeof(buffer))return (uint64_t)(uintptr_t)"";
    char* out=nq_string_alloc((size_t)n+1u);
    memcpy(out,buffer,(size_t)n+1u);
    return (uint64_t)(uintptr_t)out;
}
)C";

const char* runtimeHostIo=R"C(
#if !defined(_WIN32)
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static uint64_t stringToBytes(uint64_t s_bits,uint64_t dst_bits,uint64_t max_len){
    const char* s=(const char*)(uintptr_t)s_bits;
    uint8_t* dst=(uint8_t*)(uintptr_t)dst_bits;
    if(!dst)return (uint64_t)(int64_t)-1;
    if(!s)return 0u;
    size_t slen=strlen(s);
    size_t copyLen=slen<(size_t)max_len?slen:(size_t)max_len;
    if(copyLen>0)memcpy(dst,s,copyLen);
    return (uint64_t)copyLen;
}
static uint64_t bytesToString(uint64_t src_bits,uint64_t len){
    const uint8_t* src=(const uint8_t*)(uintptr_t)src_bits;
    if(!src&&len>0)return (uint64_t)(uintptr_t)"";
    char* out=nq_string_alloc((size_t)len+1u);
    if(len>0)memcpy(out,src,(size_t)len);
    out[(size_t)len]='\0';
    return (uint64_t)(uintptr_t)out;
}
static uint64_t noeHostSha256(uint64_t src_bits,uint64_t len_bits,uint64_t dst_bits,uint64_t cap_bits){
    const uint8_t* src=(const uint8_t*)(uintptr_t)src_bits;
    size_t len=(size_t)len_bits;
    uint8_t* dst=(uint8_t*)(uintptr_t)dst_bits;
    size_t cap=(size_t)cap_bits;
    if(cap<32u||(!src&&len>0)||!dst)return (uint64_t)(int64_t)-1;
    static const uint32_t K[64]={
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    uint32_t H[8]={0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    uint8_t blk[64];
    size_t pos=0;
    #define NQ_ROTR32(x,n) (((x)>>(n))|((x)<<(32-(n))))
    #define NQ_SHA_BLK(p) do { \
        uint32_t W[64]; \
        for(int i=0;i<16;++i) W[i]=((uint32_t)(p)[i*4]<<24)|((uint32_t)(p)[i*4+1]<<16)|((uint32_t)(p)[i*4+2]<<8)|((uint32_t)(p)[i*4+3]); \
        for(int i=16;i<64;++i){uint32_t s0=NQ_ROTR32(W[i-15],7)^NQ_ROTR32(W[i-15],18)^(W[i-15]>>3);uint32_t s1=NQ_ROTR32(W[i-2],17)^NQ_ROTR32(W[i-2],19)^(W[i-2]>>10);W[i]=W[i-16]+s0+W[i-7]+s1;} \
        uint32_t a=H[0],b=H[1],c=H[2],d=H[3],e=H[4],f=H[5],g=H[6],h=H[7]; \
        for(int i=0;i<64;++i){uint32_t S1=NQ_ROTR32(e,6)^NQ_ROTR32(e,11)^NQ_ROTR32(e,25);uint32_t ch=(e&f)^((~e)&g);uint32_t t1=h+S1+ch+K[i]+W[i];uint32_t S0=NQ_ROTR32(a,2)^NQ_ROTR32(a,13)^NQ_ROTR32(a,22);uint32_t maj=(a&b)^(a&c)^(b&c);uint32_t t2=S0+maj;h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;} \
        H[0]+=a;H[1]+=b;H[2]+=c;H[3]+=d;H[4]+=e;H[5]+=f;H[6]+=g;H[7]+=h; \
    } while(0)
    while(pos+64u<=len){NQ_SHA_BLK(src+pos);pos+=64u;}
    size_t rem=len-pos;
    if(rem>0)memcpy(blk,src+pos,rem);
    blk[rem++]=0x80u;
    if(rem>56u){memset(blk+rem,0,64u-rem);NQ_SHA_BLK(blk);rem=0;}
    memset(blk+rem,0,56u-rem);
    uint64_t bitlen=(uint64_t)len*8u;
    for(int i=0;i<8;++i)blk[56+i]=(uint8_t)(bitlen>>(56-i*8));
    NQ_SHA_BLK(blk);
    #undef NQ_SHA_BLK
    #undef NQ_ROTR32
    for(int i=0;i<8;++i){dst[i*4]=(uint8_t)(H[i]>>24);dst[i*4+1]=(uint8_t)(H[i]>>16);dst[i*4+2]=(uint8_t)(H[i]>>8);dst[i*4+3]=(uint8_t)H[i];}
    return 0u;
}
#if !defined(_WIN32)
static uint64_t fileOpen(uint64_t path_bits,uint64_t flags_bits){
    const char* path=(const char*)(uintptr_t)path_bits;
    if(!path)return (uint64_t)(int64_t)-1;
    uint32_t flags=(uint32_t)flags_bits;
    int oflags=0;
    int canR=(flags&1u)!=0, canW=(flags&2u)!=0;
    if(canR&&canW)oflags|=O_RDWR; else if(canW)oflags|=O_WRONLY; else oflags|=O_RDONLY;
    if(flags&4u)oflags|=O_CREAT;
    if(flags&8u)oflags|=O_TRUNC;
    if(flags&16u)oflags|=O_APPEND;
    int fd=open(path,oflags,0600);
    return (uint64_t)(int64_t)(fd<0?-errno:fd);
}
static uint64_t fileClose(uint64_t fd_bits){
    int r=close((int)(int64_t)fd_bits);
    return (uint64_t)(int64_t)(r<0?-errno:0);
}
static uint64_t fileRead(uint64_t fd_bits,uint64_t ptr_bits,uint64_t count_bits){
    void* ptr=(void*)(uintptr_t)ptr_bits;
    size_t count=(size_t)count_bits;
    if(!ptr&&count>0)return (uint64_t)(int64_t)-1;
    ssize_t n=read((int)(int64_t)fd_bits,ptr,count);
    return (uint64_t)(int64_t)(n<0?-errno:n);
}
static uint64_t fileWrite(uint64_t fd_bits,uint64_t ptr_bits,uint64_t count_bits){
    const void* ptr=(const void*)(uintptr_t)ptr_bits;
    size_t count=(size_t)count_bits;
    if(!ptr&&count>0)return (uint64_t)(int64_t)-1;
    ssize_t n=write((int)(int64_t)fd_bits,ptr,count);
    return (uint64_t)(int64_t)(n<0?-errno:n);
}
static uint64_t fileSeek(uint64_t fd_bits,uint64_t off_bits,uint64_t orig_bits){
    int orig=(int)(int64_t)orig_bits;
    int whence=(orig==0)?SEEK_SET:((orig==1)?SEEK_CUR:SEEK_END);
    off_t r=lseek((int)(int64_t)fd_bits,(off_t)(int64_t)off_bits,whence);
    return (uint64_t)(int64_t)(r<(off_t)0?-errno:(int64_t)r);
}
static uint64_t fileFlush(uint64_t fd_bits){(void)fd_bits;return 0u;}
static uint64_t fileSync(uint64_t fd_bits){
    int r=fsync((int)(int64_t)fd_bits);
    return (uint64_t)(int64_t)(r<0?-errno:0);
}
static uint64_t fileTruncate(uint64_t fd_bits,uint64_t len_bits){
    int r=ftruncate((int)(int64_t)fd_bits,(off_t)len_bits);
    return (uint64_t)(int64_t)(r<0?-errno:0);
}
static uint64_t fileLock(uint64_t fd_bits,uint64_t excl_bits){
    int r=flock((int)(int64_t)fd_bits,excl_bits?LOCK_EX:LOCK_SH);
    return (uint64_t)(int64_t)(r<0?-errno:0);
}
static uint64_t fileUnlock(uint64_t fd_bits){
    int r=flock((int)(int64_t)fd_bits,LOCK_UN);
    return (uint64_t)(int64_t)(r<0?-errno:0);
}
static uint64_t fileInode(uint64_t fd_bits){
    struct stat st;
    if(fstat((int)(int64_t)fd_bits,&st)==0)return (uint64_t)(int64_t)st.st_ino;
    return (uint64_t)(int64_t)-errno;
}
static uint64_t fileDev(uint64_t fd_bits){
    struct stat st;
    if(fstat((int)(int64_t)fd_bits,&st)==0)return (uint64_t)(int64_t)st.st_dev;
    return (uint64_t)(int64_t)-errno;
}
static uint64_t fsExists(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    struct stat st;
    return (p&&stat(p,&st)==0)?1u:0u;
}
static uint64_t fsIsDirectory(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    struct stat st;
    return (p&&stat(p,&st)==0&&S_ISDIR(st.st_mode))?1u:0u;
}
static uint64_t fsIsFile(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    struct stat st;
    return (p&&stat(p,&st)==0&&S_ISREG(st.st_mode))?1u:0u;
}
static uint64_t fsCreateDirectory(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    if(!p)return (uint64_t)(int64_t)-1;
    int r=mkdir(p,0755);
    if(r<0&&errno==EEXIST){struct stat st;if(stat(p,&st)==0&&S_ISDIR(st.st_mode))return 0u;}
    return (uint64_t)(int64_t)(r<0?-errno:0);
}
static uint64_t fsCreateDirectories(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    if(!p||!*p)return 0u;
    size_t len=strlen(p);
    char* tmp=(char*)malloc(len+1u);
    if(!tmp)return (uint64_t)(int64_t)-ENOMEM;
    memcpy(tmp,p,len+1u);
    for(size_t i=1;i<len;++i){
        if(tmp[i]=='/'){tmp[i]='\0';if(mkdir(tmp,0755)<0&&errno!=EEXIST){int e=errno;free(tmp);return (uint64_t)(int64_t)-e;}tmp[i]='/';}
    }
    int r=mkdir(tmp,0755);
    int e=(r<0&&errno!=EEXIST)?-errno:0;
    free(tmp);
    return (uint64_t)(int64_t)e;
}
static uint64_t fsRemove(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    if(!p)return (uint64_t)(int64_t)-1;
    int r=remove(p);
    if(r<0&&errno==ENOENT)return 0u;
    return (uint64_t)(int64_t)(r<0?-errno:0);
}
static int nq_remove_tree_rec(const char* p){
    struct stat st;
    if(lstat(p,&st)<0)return (errno==ENOENT)?0:-errno;
    if(S_ISDIR(st.st_mode)){
        DIR* d=opendir(p);
        if(!d)return -errno;
        struct dirent* ent;
        size_t plen=strlen(p);
        while((ent=readdir(d))!=NULL){
            if(strcmp(ent->d_name,".")==0||strcmp(ent->d_name,"..")==0)continue;
            size_t nlen=strlen(ent->d_name);
            char* sub=(char*)malloc(plen+nlen+2u);
            if(!sub){closedir(d);return -ENOMEM;}
            memcpy(sub,p,plen);sub[plen]='/';memcpy(sub+plen+1u,ent->d_name,nlen+1u);
            int r=nq_remove_tree_rec(sub);
            free(sub);
            if(r<0){closedir(d);return r;}
        }
        closedir(d);
        return rmdir(p)<0?-errno:0;
    }
    return unlink(p)<0?-errno:0;
}
static uint64_t fsRemoveTree(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    if(!p)return (uint64_t)(int64_t)-1;
    return (uint64_t)(int64_t)nq_remove_tree_rec(p);
}
static uint64_t fsRename(uint64_t from_bits,uint64_t to_bits){
    const char* f=(const char*)(uintptr_t)from_bits;
    const char* t=(const char*)(uintptr_t)to_bits;
    if(!f||!t)return (uint64_t)(int64_t)-1;
    int r=rename(f,t);
    return (uint64_t)(int64_t)(r<0?-errno:0);
}
static uint64_t fsCopyFile(uint64_t from_bits,uint64_t to_bits,uint64_t ow_bits){
    const char* f=(const char*)(uintptr_t)from_bits;
    const char* t=(const char*)(uintptr_t)to_bits;
    if(!f||!t)return (uint64_t)(int64_t)-1;
    int in=open(f,O_RDONLY);
    if(in<0)return (uint64_t)(int64_t)-errno;
    int out=open(t,O_WRONLY|O_CREAT|(ow_bits?O_TRUNC:O_EXCL),0600);
    if(out<0){int e=errno;close(in);return (uint64_t)(int64_t)-e;}
    char buf[8192];ssize_t n;int err=0;
    while((n=read(in,buf,sizeof(buf)))>0){
        ssize_t w=0;
        while(w<n){ssize_t c=write(out,buf+w,(size_t)(n-w));if(c<=0){err=errno;break;}w+=c;}
        if(err)break;
    }
    if(n<0&&!err)err=errno;
    close(in);close(out);
    return (uint64_t)(int64_t)(err?-err:0);
}
static uint64_t fsFileSize(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    struct stat st;
    if(!p||stat(p,&st)<0)return (uint64_t)(int64_t)-errno;
    return (uint64_t)(int64_t)st.st_size;
}
static uint64_t fsModifiedMillis(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    struct stat st;
    if(!p||stat(p,&st)<0)return (uint64_t)(int64_t)-errno;
    return (uint64_t)((int64_t)st.st_mtime*1000LL);
}
static uint64_t fsCanonical(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    if(!p)return (uint64_t)(uintptr_t)"";
    char* rp=realpath(p,NULL);
    if(!rp)return p_bits;
    size_t len=strlen(rp);
    char* out=nq_string_alloc(len+1u);
    memcpy(out,rp,len+1u);
    free(rp);
    return (uint64_t)(uintptr_t)out;
}
static uint64_t fsCurrentDirectory(void){
    char* cwd=getcwd(NULL,0);
    if(!cwd)return (uint64_t)(uintptr_t)"";
    size_t len=strlen(cwd);
    char* out=nq_string_alloc(len+1u);
    memcpy(out,cwd,len+1u);
    free(cwd);
    return (uint64_t)(uintptr_t)out;
}
static uint64_t fsSetCurrentDirectory(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    if(!p)return (uint64_t)(int64_t)-1;
    int r=chdir(p);
    return (uint64_t)(int64_t)(r<0?-errno:0);
}
static uint64_t fsDirectorySync(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    if(!p)return (uint64_t)(int64_t)-1;
    int fd=open(p,O_RDONLY|O_DIRECTORY);
    if(fd<0)return (uint64_t)(int64_t)-errno;
    int r=fsync(fd);
    int e=r<0?-errno:0;
    close(fd);
    return (uint64_t)(int64_t)e;
}
static uint64_t fsInode(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    struct stat st;
    if(p&&stat(p,&st)==0)return (uint64_t)(int64_t)st.st_ino;
    return (uint64_t)(int64_t)-errno;
}
static uint64_t fsDev(uint64_t p_bits){
    const char* p=(const char*)(uintptr_t)p_bits;
    struct stat st;
    if(p&&stat(p,&st)==0)return (uint64_t)(int64_t)st.st_dev;
    return (uint64_t)(int64_t)-errno;
}
static uint64_t threadSpawn(uint64_t entry_bits,uint64_t ctx_bits){
    (void)entry_bits;(void)ctx_bits;
    return (uint64_t)(int64_t)-1;
}
static uint64_t threadJoin(uint64_t handle_bits){(void)handle_bits;return (uint64_t)(int64_t)-1;}
static uint64_t threadDetach(uint64_t handle_bits){(void)handle_bits;return (uint64_t)(int64_t)-1;}
static void threadYield(void){usleep(0);}
static uint64_t threadSleepMillis(uint64_t ms_bits){
    int64_t ms=(int64_t)ms_bits;
    if(ms>0)usleep((useconds_t)(ms*1000LL));
    return 0u;
}
static uint64_t threadCurrentId(void){return (uint64_t)(uintptr_t)getpid();}
#endif
)C";

struct NativeAbiProvider {
    const char* name;
    const char* declaration;
    const char* include;
    bool definedInRuntime;
    const char* resultCast;
    std::vector<const char*> argumentCasts;
    const char* library=nullptr;
};

// This registry is deliberately typed.  The old name-only allow-list emitted
// `extern int64_t name(...);`, which is rejected by C11 and also hid ABI
// mismatches until link time.  Providers either refer to an embedded runtime
// definition or carry the exact public C declaration supplied by the SDK.
const NativeAbiProvider* nativeAbiProvider(const std::string& name){
    static const std::vector<NativeAbiProvider> providers={
        {"intToString",nullptr,nullptr,true,nullptr,{}},
        {"textEquals",nullptr,nullptr,true,nullptr,{}},
        {"stringToBytes",nullptr,nullptr,true,nullptr,{}},
        {"bytesToString",nullptr,nullptr,true,nullptr,{}},
        {"noeHostSha256",nullptr,nullptr,true,nullptr,{}},
        {"fileOpen",nullptr,nullptr,true,nullptr,{}},
        {"fileClose",nullptr,nullptr,true,nullptr,{}},
        {"fileRead",nullptr,nullptr,true,nullptr,{}},
        {"fileWrite",nullptr,nullptr,true,nullptr,{}},
        {"fileSeek",nullptr,nullptr,true,nullptr,{}},
        {"fileFlush",nullptr,nullptr,true,nullptr,{}},
        {"fileSync",nullptr,nullptr,true,nullptr,{}},
        {"fileTruncate",nullptr,nullptr,true,nullptr,{}},
        {"fileLock",nullptr,nullptr,true,nullptr,{}},
        {"fileUnlock",nullptr,nullptr,true,nullptr,{}},
        {"fileInode",nullptr,nullptr,true,nullptr,{}},
        {"fileDev",nullptr,nullptr,true,nullptr,{}},
        {"fsExists",nullptr,nullptr,true,nullptr,{}},
        {"fsIsDirectory",nullptr,nullptr,true,nullptr,{}},
        {"fsIsFile",nullptr,nullptr,true,nullptr,{}},
        {"fsCreateDirectory",nullptr,nullptr,true,nullptr,{}},
        {"fsCreateDirectories",nullptr,nullptr,true,nullptr,{}},
        {"fsRemove",nullptr,nullptr,true,nullptr,{}},
        {"fsRemoveTree",nullptr,nullptr,true,nullptr,{}},
        {"fsRename",nullptr,nullptr,true,nullptr,{}},
        {"fsCopyFile",nullptr,nullptr,true,nullptr,{}},
        {"fsFileSize",nullptr,nullptr,true,nullptr,{}},
        {"fsModifiedMillis",nullptr,nullptr,true,nullptr,{}},
        {"fsCanonical",nullptr,nullptr,true,nullptr,{}},
        {"fsCurrentDirectory",nullptr,nullptr,true,nullptr,{}},
        {"fsSetCurrentDirectory",nullptr,nullptr,true,nullptr,{}},
        {"fsDirectorySync",nullptr,nullptr,true,nullptr,{}},
        {"fsInode",nullptr,nullptr,true,nullptr,{}},
        {"fsDev",nullptr,nullptr,true,nullptr,{}},
        {"threadSpawn",nullptr,nullptr,true,nullptr,{}},
        {"threadJoin",nullptr,nullptr,true,nullptr,{}},
        {"threadDetach",nullptr,nullptr,true,nullptr,{}},
        {"threadYield","void threadYield(void);",nullptr,true,nullptr,{}},
        {"threadSleepMillis",nullptr,nullptr,true,nullptr,{}},
        {"threadCurrentId",nullptr,nullptr,true,nullptr,{}},
        {"httpServerListen",nullptr,nullptr,true,nullptr,{}},
        {"httpServerAccept",nullptr,nullptr,true,nullptr,{}},
        {"httpServerRespondTyped",nullptr,nullptr,true,nullptr,{}},
        {"httpServerRespond",nullptr,nullptr,true,nullptr,{}},
        {"httpServerRespondBase64",nullptr,nullptr,true,nullptr,{}},
        {"httpServerReadMethod",nullptr,nullptr,true,nullptr,{}},
        {"httpServerRouteMatches",nullptr,nullptr,true,nullptr,{}},
        {"httpServerRedirectStatic",nullptr,nullptr,true,nullptr,{}},
        {"httpServerAcceptStatic",nullptr,nullptr,true,nullptr,{}},
        {"httpServerRequestMethod",nullptr,nullptr,true,nullptr,{}},
        {"httpServerRequestPath",nullptr,nullptr,true,nullptr,{}},
        {"httpServerRequestBody",nullptr,nullptr,true,nullptr,{}},
        {"httpServerRequestHeader",nullptr,nullptr,true,nullptr,{}},
        {"httpServerCancelled",nullptr,nullptr,true,nullptr,{}},
        {"httpServerAbortRequest",nullptr,nullptr,true,nullptr,{}},
        {"httpServerClose",nullptr,nullptr,true,nullptr,{}},
        {"websocketUpgrade",nullptr,nullptr,true,nullptr,{}},
        {"websocketSendText",nullptr,nullptr,true,nullptr,{}},
        {"websocketReceiveText",nullptr,nullptr,true,nullptr,{}},
        {"websocketClose",nullptr,nullptr,true,nullptr,{}},
        {"noemailerNetConnect","intptr_t noemailerNetConnect(const unsigned char*,size_t,unsigned,int);",nullptr,false,"(uint64_t)(int64_t)",{"(const unsigned char*)(uintptr_t)","(size_t)","(unsigned)","(int)"},"noemailer_native"},
        {"noemailerNetStartTLS","int noemailerNetStartTLS(uintptr_t,const unsigned char*,size_t);",nullptr,false,"(uint64_t)(int64_t)",{"(uintptr_t)","(const unsigned char*)(uintptr_t)","(size_t)"},"noemailer_native"},
        {"noemailerNetRead","ptrdiff_t noemailerNetRead(uintptr_t,unsigned char*,size_t);",nullptr,false,"(uint64_t)(int64_t)",{"(uintptr_t)","(unsigned char*)(uintptr_t)","(size_t)"},"noemailer_native"},
        {"noemailerNetWrite","ptrdiff_t noemailerNetWrite(uintptr_t,unsigned char*,size_t);",nullptr,false,"(uint64_t)(int64_t)",{"(uintptr_t)","(unsigned char*)(uintptr_t)","(size_t)"},"noemailer_native"},
        {"noemailerNetVerified","int noemailerNetVerified(uintptr_t);",nullptr,false,"(uint64_t)(int64_t)",{"(uintptr_t)"},"noemailer_native"},
        {"noemailerNetClose","int noemailerNetClose(uintptr_t);",nullptr,false,"(uint64_t)(int64_t)",{"(uintptr_t)"},"noemailer_native"},
        {"noemailerDkimSign","ptrdiff_t noemailerDkimSign(const unsigned char*,size_t,const unsigned char*,size_t,const unsigned char*,size_t,const unsigned char*,size_t,unsigned char*,size_t);",nullptr,false,"(uint64_t)(int64_t)",{"(const unsigned char*)(uintptr_t)","(size_t)","(const unsigned char*)(uintptr_t)","(size_t)","(const unsigned char*)(uintptr_t)","(size_t)","(const unsigned char*)(uintptr_t)","(size_t)","(unsigned char*)(uintptr_t)","(size_t)"},"noemailer_native"},
        {"noemailerQueueOpen","intptr_t noemailerQueueOpen(const unsigned char*,size_t);",nullptr,false,"(uint64_t)(int64_t)",{"(const unsigned char*)(uintptr_t)","(size_t)"},"noemailer_native"},
        {"noemailerQueueClose","int noemailerQueueClose(uintptr_t);",nullptr,false,"(uint64_t)(int64_t)",{"(uintptr_t)"},"noemailer_native"},
        {"noemailerQueueEnqueue","int noemailerQueueEnqueue(uintptr_t,const unsigned char*,size_t,const unsigned char*,size_t,const unsigned char*,size_t,unsigned char*);",nullptr,false,"(uint64_t)(int64_t)",{"(uintptr_t)","(const unsigned char*)(uintptr_t)","(size_t)","(const unsigned char*)(uintptr_t)","(size_t)","(const unsigned char*)(uintptr_t)","(size_t)","(unsigned char*)(uintptr_t)"},"noemailer_native"},
        {"noemailerQueueClaim","int noemailerQueueClaim(uintptr_t,unsigned char*,unsigned char*,unsigned char*,size_t,unsigned char*,size_t,unsigned char*,size_t,size_t*);",nullptr,false,"(uint64_t)(int64_t)",{"(uintptr_t)","(unsigned char*)(uintptr_t)","(unsigned char*)(uintptr_t)","(unsigned char*)(uintptr_t)","(size_t)","(unsigned char*)(uintptr_t)","(size_t)","(unsigned char*)(uintptr_t)","(size_t)","(size_t*)(uintptr_t)"},"noemailer_native"},
        {"noemailerQueueFinish","int noemailerQueueFinish(uintptr_t,const unsigned char*,const unsigned char*,int,int,int);",nullptr,false,"(uint64_t)(int64_t)",{"(uintptr_t)","(const unsigned char*)(uintptr_t)","(const unsigned char*)(uintptr_t)","(int)","(int)","(int)"},"noemailer_native"},
        {"noemailerQueueRecover","int noemailerQueueRecover(uintptr_t);",nullptr,false,"(uint64_t)(int64_t)",{"(uintptr_t)"},"noemailer_native"},
        {"noemailerServiceRun","int noemailerServiceRun(void);",nullptr,false,"(uint64_t)(int64_t)",{},"noemailer_native"},
        {"nq_ai_gemm","int64_t nq_ai_gemm(const nq_ai_gemm_request*);","noqeri/ai_framework_c.h",false,"(uint64_t)(int64_t)",{"(const nq_ai_gemm_request*)(uintptr_t)"},"noqeri_ai"},
        {"nq_ai_softmax","int64_t nq_ai_softmax(const nq_ai_softmax_request*);","noqeri/ai_framework_c.h",false,"(uint64_t)(int64_t)",{"(const nq_ai_softmax_request*)(uintptr_t)"},"noqeri_ai"},
        {"nq_ai_sgd","int64_t nq_ai_sgd(const nq_ai_sgd_request*);","noqeri/ai_framework_c.h",false,"(uint64_t)(int64_t)",{"(const nq_ai_sgd_request*)(uintptr_t)"},"noqeri_ai"},
        {"nq_ai_adamw_step","int64_t nq_ai_adamw_step(const nq_ai_adamw_request*);","noqeri/ai_framework_c.h",false,"(uint64_t)(int64_t)",{"(const nq_ai_adamw_request*)(uintptr_t)"},"noqeri_ai"},
        {"nq_ai_tape_execute","int64_t nq_ai_tape_execute(const nq_ai_tape_request*);","noqeri/ai_framework_c.h",false,"(uint64_t)(int64_t)",{"(const nq_ai_tape_request*)(uintptr_t)"},"noqeri_ai"},
        {"nq_ai_bpe_encode","int64_t nq_ai_bpe_encode(const nq_ai_bpe_request*);","noqeri/ai_framework_c.h",false,"(uint64_t)(int64_t)",{"(const nq_ai_bpe_request*)(uintptr_t)"},"noqeri_ai"},
        {"nq_ai_transformer_train_generate","int64_t nq_ai_transformer_train_generate(const nq_ai_transformer_request*);","noqeri/ai_framework_c.h",false,"(uint64_t)(int64_t)",{"(const nq_ai_transformer_request*)(uintptr_t)"},"noqeri_ai"},
        {"nq_ai_model_train","int64_t nq_ai_model_train(const nq_ai_model_train_request*);","noqeri/ai_framework_c.h",false,"(uint64_t)(int64_t)",{"(const nq_ai_model_train_request*)(uintptr_t)"},"noqeri_ai"},
        {"nq_ai_model_generate","int64_t nq_ai_model_generate(const nq_ai_model_generate_request*);","noqeri/ai_framework_c.h",false,"(uint64_t)(int64_t)",{"(const nq_ai_model_generate_request*)(uintptr_t)"},"noqeri_ai"},
        {"nq_ai_model_release","int64_t nq_ai_model_release(uint64_t);","noqeri/ai_framework_c.h",false,"(uint64_t)(int64_t)",{},"noqeri_ai"},
        {"nq_ai_matrix_execute","int64_t nq_ai_matrix_execute(const nq_ai_matrix_request*);","noqeri/ai_matrix_c.h",false,"(uint64_t)(int64_t)",{"(const nq_ai_matrix_request*)(uintptr_t)"},"noqeri_ai"},
        {"nq_vk_open","int64_t nq_vk_open(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t);","noqeri/vulkan_render.h",false,"(uint64_t)(int64_t)",{},"noqeri_vulkan_render"},
        {"nq_vk_draw","int64_t nq_vk_draw(int64_t,const double*,uint64_t,uint64_t,uint32_t*,uint64_t);","noqeri/vulkan_render.h",false,"(uint64_t)(int64_t)",{"","(const double*)(uintptr_t)","","","(uint32_t*)(uintptr_t)",""},"noqeri_vulkan_render"},
        {"nq_vk_device_type","int64_t nq_vk_device_type(int64_t);","noqeri/vulkan_render.h",false,"(uint64_t)(int64_t)",{},"noqeri_vulkan_render"},
        {"nq_vk_close","int64_t nq_vk_close(int64_t);","noqeri/vulkan_render.h",false,"(uint64_t)(int64_t)",{},"noqeri_vulkan_render"},
        {"nq_swarm_dispatch","int64_t nq_swarm_dispatch(uint64_t,uint64_t,uint64_t,void*);","noqeri/compute_runtime.h",false,"(uint64_t)(int64_t)",{"","","","(void*)(uintptr_t)"},"noqeri_compute_runtime"},
        {"nq_swarm_thread_token","uint64_t nq_swarm_thread_token(void);","noqeri/compute_runtime.h",false,nullptr,{},"noqeri_compute_runtime"},
        {"nq_compute_cpu_features","nq_compute_feature_mask nq_compute_cpu_features(void);","noqeri/compute_runtime.h",false,"(uint64_t)",{},"noqeri_compute_runtime"},
        {"nq_compute_aligned_alloc","void* nq_compute_aligned_alloc(size_t,size_t);","noqeri/compute_runtime.h",false,"(uint64_t)(uintptr_t)",{"(size_t)","(size_t)"},"noqeri_compute_runtime"},
        {"nq_compute_aligned_free","void nq_compute_aligned_free(void*);","noqeri/compute_runtime.h",false,nullptr,{"(void*)(uintptr_t)"},"noqeri_compute_runtime"},
        {"nq_compute_monotonic_ns","uint64_t nq_compute_monotonic_ns(void);","noqeri/compute_runtime.h",false,"(uint64_t)",{},"noqeri_compute_runtime"},
        {"nq_leash_arena_create","nq_leash_arena* nq_leash_arena_create(size_t);","noqeri/leash_runtime.h",false,"(uint64_t)(uintptr_t)",{"(size_t)"},"noqeri_leash_runtime"},
        {"nq_leash_arena_alloc","void* nq_leash_arena_alloc(nq_leash_arena*,size_t,size_t);","noqeri/leash_runtime.h",false,"(uint64_t)(uintptr_t)",{"(nq_leash_arena*)(uintptr_t)","(size_t)","(size_t)"},"noqeri_leash_runtime"},
        {"nq_leash_arena_reset","void nq_leash_arena_reset(nq_leash_arena*);","noqeri/leash_runtime.h",false,nullptr,{"(nq_leash_arena*)(uintptr_t)"},"noqeri_leash_runtime"},
        {"nq_leash_arena_destroy","void nq_leash_arena_destroy(nq_leash_arena*);","noqeri/leash_runtime.h",false,nullptr,{"(nq_leash_arena*)(uintptr_t)"},"noqeri_leash_runtime"},
        {"nq_leash_arena_used","size_t nq_leash_arena_used(const nq_leash_arena*);","noqeri/leash_runtime.h",false,"(uint64_t)",{"(const nq_leash_arena*)(uintptr_t)"},"noqeri_leash_runtime"},
        {"nq_leash_pin_current_thread","int nq_leash_pin_current_thread(unsigned);","noqeri/leash_runtime.h",false,"(uint64_t)(int64_t)",{"(unsigned)"},"noqeri_leash_runtime"},
        {"nq_host_read_bytes","int64_t nq_host_read_bytes(uint64_t,void*,uint64_t);",nullptr,false,"(uint64_t)(int64_t)",{"","(void*)(uintptr_t)",""},nullptr},
        {"nq_host_replace_bytes","int64_t nq_host_replace_bytes(uint64_t,uint64_t,const void*,uint64_t);",nullptr,false,"(uint64_t)(int64_t)",{"","","(const void*)(uintptr_t)",""},nullptr},
        {"nq_collection_new","int64_t nq_collection_new(int64_t);",nullptr,false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_collection_add","int64_t nq_collection_add(int64_t,int64_t,int64_t);",nullptr,false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_collection_get","int64_t nq_collection_get(int64_t,int64_t,int64_t*);",nullptr,false,"(uint64_t)(int64_t)",{"","","(int64_t*)(uintptr_t)"},"noqeri_owned_collections"},
        {"nq_collection_set","int64_t nq_collection_set(int64_t,int64_t,int64_t);",nullptr,false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_collection_pop","int64_t nq_collection_pop(int64_t,int64_t*);",nullptr,false,"(uint64_t)(int64_t)",{"","(int64_t*)(uintptr_t)"},"noqeri_owned_collections"},
        {"nq_collection_size","int64_t nq_collection_size(int64_t);",nullptr,false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_collection_remove","int64_t nq_collection_remove(int64_t,int64_t);",nullptr,false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_collection_clear","int64_t nq_collection_clear(int64_t);",nullptr,false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_collection_close","int64_t nq_collection_close(int64_t);",nullptr,false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_value_list_new_copy","int64_t nq_value_list_new_copy(uint64_t,uint64_t);","noqeri/owned_value_list.h",false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_value_list_append","int64_t nq_value_list_append(int64_t,const void*);","noqeri/owned_value_list.h",false,"(uint64_t)(int64_t)",{"","(const void*)(uintptr_t)"},"noqeri_owned_collections"},
        {"nq_value_list_get","int64_t nq_value_list_get(int64_t,int64_t,void*);","noqeri/owned_value_list.h",false,"(uint64_t)(int64_t)",{"","","(void*)(uintptr_t)"},"noqeri_owned_collections"},
        {"nq_value_list_remove","int64_t nq_value_list_remove(int64_t,int64_t);","noqeri/owned_value_list.h",false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_value_list_size","int64_t nq_value_list_size(int64_t);","noqeri/owned_value_list.h",false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_value_list_clear","int64_t nq_value_list_clear(int64_t);","noqeri/owned_value_list.h",false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_value_list_close","int64_t nq_value_list_close(int64_t);","noqeri/owned_value_list.h",false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_value_map_new_copy","int64_t nq_value_map_new_copy(uint64_t,uint64_t,uint64_t,uint64_t);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_value_map_put","int64_t nq_value_map_put(int64_t,const void*,const void*);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{"","(const void*)(uintptr_t)","(const void*)(uintptr_t)"},"noqeri_owned_collections"},
        {"nq_value_map_get","int64_t nq_value_map_get(int64_t,const void*,void*);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{"","(const void*)(uintptr_t)","(void*)(uintptr_t)"},"noqeri_owned_collections"},
        {"nq_value_map_remove","int64_t nq_value_map_remove(int64_t,const void*);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{"","(const void*)(uintptr_t)"},"noqeri_owned_collections"},
        {"nq_value_map_size","int64_t nq_value_map_size(int64_t);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_value_map_close","int64_t nq_value_map_close(int64_t);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_value_set_new_copy","int64_t nq_value_set_new_copy(uint64_t,uint64_t);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_value_set_add","int64_t nq_value_set_add(int64_t,const void*);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{"","(const void*)(uintptr_t)"},"noqeri_owned_collections"},
        {"nq_value_set_has","int64_t nq_value_set_has(int64_t,const void*);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{"","(const void*)(uintptr_t)"},"noqeri_owned_collections"},
        {"nq_value_set_remove","int64_t nq_value_set_remove(int64_t,const void*);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{"","(const void*)(uintptr_t)"},"noqeri_owned_collections"},
        {"nq_value_set_size","int64_t nq_value_set_size(int64_t);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_value_set_close","int64_t nq_value_set_close(int64_t);","noqeri/owned_value_map.h",false,"(uint64_t)(int64_t)",{},"noqeri_owned_collections"},
        {"nq_os_framebuffer_memory","uint32_t* nq_os_framebuffer_memory(void);","noqeri/graphics_fastpath.h",false,"(uint64_t)(uintptr_t)",{},"noqeri_graphics_fastpath"},
        {"nq_os_renderer_present","int nq_os_renderer_present(const uint32_t*, size_t, uint32_t, uint32_t);",nullptr,false,"(uint64_t)(int64_t)",{"(const uint32_t*)(uintptr_t)","(size_t)","(uint32_t)","(uint32_t)"},nullptr},
        {"nq_os_renderer_pump","int nq_os_renderer_pump(uint32_t);",nullptr,false,"(uint64_t)(int64_t)",{"(uint32_t)"},nullptr},
        {"nq_os_renderer_close","int nq_os_renderer_close(void);",nullptr,false,"(uint64_t)(int64_t)",{},nullptr},
        {"nq_os_renderer_set_scale_mode","int nq_os_renderer_set_scale_mode(int);",nullptr,false,"(uint64_t)(int64_t)",{"(int)"},nullptr},
        {"nq_gpu_mock_registers","volatile uint32_t* nq_gpu_mock_registers(void);",nullptr,false,"(uint64_t)(uintptr_t)",{},nullptr},
        {"nq_graphics_clear_argb32","int nq_graphics_clear_argb32(uint32_t*,size_t,uint32_t);","noqeri/graphics_fastpath.h",false,"(uint64_t)(int64_t)",{"(uint32_t*)(uintptr_t)"},"noqeri_graphics_fastpath"},
        {"nq_graphics_clear_rows_argb32","int nq_graphics_clear_rows_argb32(uint32_t*,size_t,size_t,size_t,size_t,uint32_t);","noqeri/graphics_fastpath.h",false,"(uint64_t)(int64_t)",{"(uint32_t*)(uintptr_t)"},"noqeri_graphics_fastpath"}
    };
    for(const auto& provider:providers)if(name==provider.name)return &provider;
    return nullptr;
}

bool nativeExternalSupported(const std::string& name){return nativeAbiProvider(name)!=nullptr;}

bool nativeAbiSignatureMatches(const NirFunction& fn,const NativeAbiProvider& provider,
                               std::string& reason){
    if(provider.definedInRuntime||!provider.declaration)return true;
    const std::string declaration=provider.declaration;
    const auto open=declaration.find('('),close=declaration.rfind(')');
    if(open==std::string::npos||close==std::string::npos||close<open){
        reason="provider declaration is malformed";return false;
    }
    const auto arguments=declaration.substr(open+1,close-open-1);
    std::vector<std::string> parameters;
    if(arguments!="void"&&!arguments.empty()){
        std::size_t begin=0;
        while(begin<=arguments.size()){
            const auto comma=arguments.find(',',begin);
            parameters.push_back(arguments.substr(begin,comma==std::string::npos?
                std::string::npos:comma-begin));
            if(comma==std::string::npos)break;
            begin=comma+1;
        }
    }
    if(fn.params.size()!=parameters.size()){
        reason="expected "+std::to_string(parameters.size())+" parameters but Noqeri declares "+
            std::to_string(fn.params.size());return false;
    }
    if(!fn.paramTypes.empty())for(std::size_t i=0;i<parameters.size();++i){
        const bool nativePointer=parameters[i].find('*')!=std::string::npos;
        const bool noqeriPointer=i<fn.paramTypes.size()&&fn.paramTypes[i].kind==TypeKind::Pointer;
        if(nativePointer!=noqeriPointer){
            reason="parameter "+std::to_string(i+1)+" pointer shape disagrees with the native provider";
            return false;
        }
    }
    const auto nameAt=declaration.find(provider.name);
    const bool nativePointerResult=nameAt!=std::string::npos&&
        declaration.substr(0,nameAt).find('*')!=std::string::npos;
    if(fn.resultType.kind!=TypeKind::Unknown&&fn.resultType.kind!=TypeKind::Void){
        const bool noqeriPointerResult=fn.resultType.kind==TypeKind::Pointer;
        if(nativePointerResult!=noqeriPointerResult){
            reason="return pointer shape disagrees with the native provider";return false;
        }
    }
    return true;
}

std::vector<std::string> requiredNativeLibraries(const NirProgram& program){
    std::unordered_set<std::string> unique;
    for(const auto& fn:program.functions)if(fn.isExtern)
        if(const auto* provider=nativeAbiProvider(fn.name);provider&&provider->library)
            unique.insert(provider->library);
    std::vector<std::string> libraries(unique.begin(),unique.end());
    std::sort(libraries.begin(),libraries.end());
    return libraries;
}

std::string cAbiType(const Type& t){
    switch(t.kind){
        case TypeKind::Void:return "void";
        case TypeKind::Bool:return "_Bool";
        case TypeKind::I8:return "int8_t";
        case TypeKind::U8:return "uint8_t";
        case TypeKind::I16:return "int16_t";
        case TypeKind::U16:return "uint16_t";
        case TypeKind::I32:return "int32_t";
        case TypeKind::U32:return "uint32_t";
        case TypeKind::I64:return "int64_t";
        case TypeKind::U64:return "uint64_t";
        case TypeKind::Isize:return "intptr_t";
        case TypeKind::Usize:return "size_t";
        case TypeKind::Float:return "double";
        case TypeKind::Pointer:return "void*";
        case TypeKind::String:return "const char*";
        default:return "uint64_t";
    }
}
std::string cAbiFromU64(const Type& t,const std::string& expr){
    switch(t.kind){
        case TypeKind::Float:return "nq_double("+expr+")";
        case TypeKind::Pointer:return "(void*)(uintptr_t)("+expr+")";
        case TypeKind::String:return "(const char*)(uintptr_t)("+expr+")";
        case TypeKind::Bool:return "(("+expr+")!=0)";
        case TypeKind::I8:case TypeKind::I16:case TypeKind::I32:case TypeKind::I64:case TypeKind::Isize:
            return "("+cAbiType(t)+")(int64_t)("+expr+")";
        case TypeKind::U8:case TypeKind::U16:case TypeKind::U32:case TypeKind::U64:case TypeKind::Usize:
            return "("+cAbiType(t)+")("+expr+")";
        default:return expr;
    }
}
std::string cAbiToU64(const Type& t,const std::string& expr){
    switch(t.kind){
        case TypeKind::Float:return "nq_bits("+expr+")";
        case TypeKind::Pointer:case TypeKind::String:return "(uint64_t)(uintptr_t)("+expr+")";
        case TypeKind::Bool:return "(uint64_t)(("+expr+")?1:0)";
        case TypeKind::I8:case TypeKind::I16:case TypeKind::I32:case TypeKind::I64:case TypeKind::Isize:
            return "(uint64_t)(int64_t)("+expr+")";
        default:return "(uint64_t)("+expr+")";
    }
}

bool emitFunction(std::ostream& out,const NirFunction& fn,
                  const std::unordered_map<std::string,std::string>& symbols,
                  const std::unordered_map<std::string,const NirFunction*>& fnMap,
                  Diagnostics& diagnostics,const std::string& symbol,bool forceStatic=false,
                  bool allowStringEquality=false) {
    if(fn.isExtern){
        if(!nativeExternalSupported(fn.name)&&fn.abiName!="C"){
            diagnostics.error("NQR-C8201",{},"portable C backend has no native ABI provider for external Noqeri function '"+fn.name+"'");
            return false;
        }
        return true;
    }
    if(fn.nextReg>1000000||fn.code.size()>1000000||fn.params.size()>64){
        diagnostics.error("NQR-C8202",{},"portable native function exceeds bounded register/instruction/argument limits");
        return false;
    }
    std::size_t aggregateArgumentBytes=0;
    for(const auto& t:fn.paramTypes){
        // Internal Noqeri records travel as pointers to their checked layout.
        // Copy at entry so writes never mutate the caller's value. C ABI records
        // and aggregate returns remain unsupported until their ABI is qualified.
        if(t.kind==TypeKind::Record && fn.abiName!="C"){
            const auto bytes=t.size(), alignment=t.alignment();
            if(bytes==0 || bytes>65536 || alignment==0 || alignment>64 ||
               (alignment&(alignment-1))!=0 || aggregateArgumentBytes>65536-bytes){
                diagnostics.error("NQR-C8209",{},"unsupported or oversized record parameter layout in '"+fn.name+"'");
                return false;
            }
            aggregateArgumentBytes+=bytes;
        }else if(!supportedScalar(t.kind)){
            diagnostics.error("NQR-C8209",{},"unsupported aggregate function argument in '"+fn.name+"'");
            return false;
        }
    }
    if(fn.resultType.kind!=TypeKind::Unknown &&
       fn.resultType.kind!=TypeKind::Void &&
       !supportedScalar(fn.resultType.kind)){
        diagnostics.error("NQR-C8209",{},"portable C11 backend does not support pointer or aggregate function returns");
        return false;
    }
    for(const auto& in:fn.code){
        const bool valid=[&](){
            switch(in.op){
            case NirOp::Const:
                return !std::holds_alternative<std::monostate>(in.literal)||in.type.kind==TypeKind::Null;
            case NirOp::Load:case NirOp::Store:case NirOp::Nop:
                return true;
            case NirOp::Unary:case NirOp::Binary:{
                if(in.args.size()!=(in.op==NirOp::Unary?1u:2u))
                    return false;
                if(in.op==NirOp::Binary&&in.text=="+"&&
                   in.args[0]<fn.registerTypes.size()&&in.args[1]<fn.registerTypes.size()&&
                   fn.registerTypes[in.args[0]].kind==TypeKind::String&&
                   fn.registerTypes[in.args[1]].kind==TypeKind::String&&
                   in.type.kind==TypeKind::String)
                    return true;
                if(allowStringEquality&&in.op==NirOp::Binary&&(in.text=="=="||in.text=="!=")&&
                   in.args[0]<fn.registerTypes.size()&&in.args[1]<fn.registerTypes.size()&&
                   fn.registerTypes[in.args[0]].kind==TypeKind::String&&
                   fn.registerTypes[in.args[1]].kind==TypeKind::String)
                    return true;
                for(const auto r:in.args){
                    if(r>=fn.registerTypes.size())return false;
                    const auto kind=fn.registerTypes[r].kind;
                    if(!(fn.registerTypes[r].isNumeric()||
                         kind==TypeKind::Bool||kind==TypeKind::Pointer||kind==TypeKind::Null))return false;
                }
                if(in.op==NirOp::Unary)
                    return in.text=="!"||in.text=="-"||in.text=="~";
                return in.text=="+"||in.text=="-"||in.text=="*"||
                       in.text=="/"||in.text=="%"||
                       in.text=="&"||in.text=="|"||in.text=="^"||
                       in.text=="<<"||in.text==">>"||
                       in.text=="=="||in.text=="!="||in.text=="<"||
                       in.text=="<="||in.text==">"||in.text==">="||
                       in.text=="&&"||in.text=="||";
            }
            case NirOp::Cast:{
                if(in.args.size()!=1)return false;
                Type src;
                if(in.args[0]<fn.registerTypes.size())src=fn.registerTypes[in.args[0]];
                return (src.isNumeric()||src.kind==TypeKind::Bool||src.kind==TypeKind::Pointer)&&
                       (in.type.isNumeric()||in.type.kind==TypeKind::Bool||in.type.kind==TypeKind::Pointer);
            }
            case NirOp::Call:case NirOp::EffectCall:{
                if(in.text=="print"||in.text=="textLength")
                    return in.args.size()==1;
                if(in.text=="clockMillis")
                    return in.args.empty();
                if(isListRuntimeCall(in.text))
                    return validListRuntimeCall(in);
                if(isInterpolationCall(in.text))
                    return in.dest.has_value() && in.args.size()==(in.text=="nq_internal_interp_join"?2u:1u);
                auto it=symbols.find(in.text);
                return it!=symbols.end()&&in.args.size()<=64;
            }
            case NirOp::Jump:case NirOp::JumpIfFalse:
                return in.target<=fn.code.size()&&
                       (in.op==NirOp::Jump||in.args.size()==1);
            case NirOp::Return:
                return in.args.size()<=1;
            case NirOp::StackAlloc:
                return in.dest.has_value();
            case NirOp::PtrOffset:
                return in.dest.has_value()&&(in.args.size()==2||in.args.size()==1);
            case NirOp::LoadMemory:
                return in.dest.has_value()&&in.args.size()==1;
            case NirOp::StoreMemory:
                return in.args.size()==2;
            case NirOp::CheckBounds:
                return in.args.size()==2;
            case NirOp::CheckNonNull:
                return in.args.size()==1;
            case NirOp::AddressOf:
                return in.dest.has_value();
            case NirOp::MakeSlice:
                return in.dest.has_value()&&in.args.size()==2;
            case NirOp::SliceData:case NirOp::SliceLen:
                return in.dest.has_value()&&in.args.size()==1;
            case NirOp::AtomicLoad:
                return in.dest.has_value()&&in.args.size()==1&&(in.width==1||in.width==2||in.width==4||in.width==8);
            case NirOp::AtomicStore:
                return in.args.size()==2&&(in.width==1||in.width==2||in.width==4||in.width==8);
            case NirOp::AtomicExchange:
                return in.dest.has_value()&&in.args.size()==2&&(in.width==1||in.width==2||in.width==4||in.width==8);
            case NirOp::AtomicCompareExchange:
                return in.dest.has_value()&&in.args.size()==3&&(in.width==1||in.width==2||in.width==4||in.width==8);
            case NirOp::AtomicFence:
                return true;
            case NirOp::Intrinsic:
                return in.text=="x86.pause"||in.text=="x86.rdtsc"||in.text=="x86.rdtscp"||
                       in.text=="x86.halt"||in.text=="x86.nop"||in.text=="x86.cli"||in.text=="x86.sti"||
                       in.text=="x86.ud2"||in.text=="x86.wbinvd"||in.text=="x86.invlpg"||in.text=="x86.clflush"||
                       in.text=="x86.cpuid_eax"||in.text=="x86.cpuid_ebx"||in.text=="x86.cpuid_ecx"||in.text=="x86.cpuid_edx"||
                       in.text=="x86.in8"||in.text=="x86.in16"||in.text=="x86.in32"||
                       in.text=="x86.out8"||in.text=="x86.out16"||in.text=="x86.out32"||
                       in.text=="x86.read_cr0"||in.text=="x86.read_cr2"||in.text=="x86.read_cr3"||
                       in.text=="x86.write_cr3"||in.text=="x86.read_cr4"||in.text=="x86.rdmsr"||in.text=="x86.wrmsr"||
                       in.text=="compiler.fence"||in.text=="cpu.mfence"||in.text=="cpu.lfence"||in.text=="cpu.sfence"||
                       in.text=="cpu.prefetch"||in.text=="cpu.popcnt"||in.text=="cpu.clz"||in.text=="cpu.ctz"||
                       in.text=="cpu.bswap32"||in.text=="cpu.bswap64"||in.text=="cpu.rotl64"||in.text=="cpu.rotr64"||
                       in.text=="arm.wfi"||in.text=="arm.wfe"||in.text=="arm.sev"||
                       in.text=="arm.dmb"||in.text=="arm.dsb"||in.text=="arm.isb"||in.text=="arm.yield"||
                       ((in.text=="atomic.fetch_add"||in.text=="atomic.fetch_sub"||in.text=="atomic.fetch_and"||
                         in.text=="atomic.fetch_or"||in.text=="atomic.fetch_xor")&&
                        in.dest.has_value()&&in.args.size()==2&&(in.width==1||in.width==2||in.width==4||in.width==8));
            case NirOp::InlineAsm:
                return !in.text.empty()&&in.text.find('\n')==std::string::npos&&in.text.find('\r')==std::string::npos&&in.text.find(':')==std::string::npos&&in.text.find('.')!=0;
            case NirOp::Try:
                return in.dest.has_value()&&in.args.size()==1;
            case NirOp::Throw:
                return in.args.size()==1;
            default:return false;
            }
        }();
        if(!valid){
            diagnostics.error("NQR-C8203",{},
                "portable C native backend rejects unsupported NIR operation in '"+fn.name+
                "' (opcode="+std::to_string(static_cast<int>(in.op))+"; no interpreter or unsafe fallback)");
            return false;
        }
        if(in.dest&&*in.dest>=fn.nextReg){
            diagnostics.error("NQR-C8204",{},"invalid destination register in portable native function '"+fn.name+"'");
            return false;
        }
        for(const auto r:in.args)if(r>=fn.nextReg){
            diagnostics.error("NQR-C8204",{},"invalid operand register in portable native function '"+fn.name+"'");
            return false;
        }
    }
    std::map<std::string,std::size_t> vars;
    for(const auto& p:fn.params)vars.emplace(p,vars.size());
    for(const auto& in:fn.code)
        if(in.op==NirOp::Load||in.op==NirOp::Store||in.op==NirOp::AddressOf)
            if(!vars.count(in.text))vars.emplace(in.text,vars.size());

    // Scalar non-negative analysis so signed non-negative '/' and '%' lower
    // cleanly to unsigned hardware division without negative-dividend fixup.
    std::vector<unsigned> definitions(fn.nextReg,0);
    std::unordered_map<Reg,std::int64_t> constantValues;
    for(const auto& in:fn.code)
        if(in.dest&&*in.dest<definitions.size())++definitions[*in.dest];
    for(const auto& in:fn.code){
        if(!in.dest||definitions[*in.dest]!=1)continue;
        if(in.op==NirOp::Const){
            if(auto v=std::get_if<std::int64_t>(&in.literal))constantValues[*in.dest]=*v;
        }else if(in.op==NirOp::Cast&&in.args.size()==1&&
                 (in.text=="int"||in.text=="i64"||in.text=="u64"||in.text=="usize"||in.text=="isize")){
            if(auto it=constantValues.find(in.args[0]);it!=constantValues.end())
                constantValues[*in.dest]=it->second;
        }
    }
    std::vector<bool> nonNegative(fn.nextReg,false);
    std::unordered_map<std::string,bool> nonNegativeVars;
    for(std::size_t r=0;r<fn.registerTypes.size()&&r<fn.nextReg;++r)
        if(unsignedInteger(fn.registerTypes[r].kind))nonNegative[r]=true;
    for(const auto& [r,val]:constantValues)
        if(val>=0&&r<nonNegative.size())nonNegative[r]=true;
    for(int pass=0;pass<4;++pass){
        bool updated=false;
        for(const auto& in:fn.code){
            if(in.op==NirOp::Store&&!in.args.empty()&&in.args[0]<nonNegative.size()){
                auto it=nonNegativeVars.find(in.text);
                if(it==nonNegativeVars.end())nonNegativeVars[in.text]=nonNegative[in.args[0]];
                else if(!nonNegative[in.args[0]])it->second=false;
            }
            if(!in.dest||*in.dest>=nonNegative.size()||nonNegative[*in.dest])continue;
            bool isNonNeg=false;
            if(in.op==NirOp::Const){
                if(auto v=std::get_if<std::int64_t>(&in.literal))isNonNeg=(*v>=0);
                else if(std::holds_alternative<bool>(in.literal))isNonNeg=true;
            }else if(in.op==NirOp::Load){
                auto it=nonNegativeVars.find(in.text);
                if(it!=nonNegativeVars.end()&&it->second)isNonNeg=true;
            }else if(in.op==NirOp::Cast&&in.args.size()==1){
                if(unsignedInteger(in.type.kind)||
                   (in.args[0]<nonNegative.size()&&nonNegative[in.args[0]]))
                    isNonNeg=true;
            }else if(in.op==NirOp::Binary&&in.args.size()==2){
                auto isNN=[&](Reg r){
                    return (r<nonNegative.size()&&nonNegative[r])||
                           (constantValues.count(r)&&constantValues.at(r)>=0);
                };
                if(in.text=="=="||in.text=="!="||in.text=="<"||in.text=="<="||
                   in.text==">"||in.text==">="||in.text=="&&"||in.text=="||")isNonNeg=true;
                else if((in.text=="+"||in.text=="*")&&isNN(in.args[0])&&isNN(in.args[1]))isNonNeg=true;
                else if(in.text=="%"&&isNN(in.args[0]))isNonNeg=true;
                else if(in.text=="/"&&isNN(in.args[0])&&constantValues.count(in.args[1])&&constantValues.at(in.args[1])>0)isNonNeg=true;
            }
            if(isNonNeg){nonNegative[*in.dest]=true;updated=true;}
        }
        if(!updated)break;
    }

    // Track upper bounds for non-negative scalars and induction variables so
    // proven uint32-range expressions lower cleanly to 32-bit AVX2 div/mod/mul.
    std::vector<bool> jumpTargets(fn.code.size()+1,false);
    for(const auto& in:fn.code){
        if((in.op==NirOp::Jump||in.op==NirOp::JumpIfFalse)&&in.target<=fn.code.size())
            jumpTargets[in.target]=true;
    }
    std::vector<std::uint64_t> maxVal(fn.nextReg,std::numeric_limits<std::uint64_t>::max());
    std::unordered_map<std::string,std::uint64_t> varMaxVal;
    std::unordered_map<std::string,std::vector<std::size_t>> varStorePcs;
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        if(fn.code[pc].op==NirOp::Store)varStorePcs[fn.code[pc].text].push_back(pc);
    }
    for(std::size_t r=0;r<fn.nextReg;++r){
        if(auto it=constantValues.find(static_cast<Reg>(r));it!=constantValues.end()&&it->second>=0)
            maxVal[r]=static_cast<std::uint64_t>(it->second);
        else if(r<fn.registerTypes.size()){
            const auto k=fn.registerTypes[r].kind;
            if(k==TypeKind::U8)maxVal[r]=255ULL;
            else if(k==TypeKind::U16)maxVal[r]=65535ULL;
            else if(k==TypeKind::U32)maxVal[r]=4294967295ULL;
            else if(k==TypeKind::Bool)maxVal[r]=1ULL;
        }
    }
    // Deduce induction variable upper bounds: init >= 0 && all increments v = v + step
    // are immediately guarded in the same loop body by v < B or v <= B.
    for(const auto& [vName,spcs]:varStorePcs){
        if(spcs.empty())continue;
        std::uint64_t bound=0;
        bool ok=true;
        for(std::size_t spc:spcs){
            const auto& st=fn.code[spc];
            if(st.isVolatile||st.args.size()!=1){ok=false;break;}
            const Reg val=st.args[0];
            if(auto it=constantValues.find(val);it!=constantValues.end()&&it->second>=0){
                bound=std::max(bound,static_cast<std::uint64_t>(it->second));
                continue;
            }
            // Check single-def Load(other) that already has varMaxVal (skip) or v + step guarded by < B
            std::int64_t step=0;
            bool isSelfInc=false;
            for(std::size_t dpc=0;dpc<spc;++dpc){
                const auto& di=fn.code[dpc];
                if(di.dest&&*di.dest==val&&di.op==NirOp::Binary&&di.text=="+"&&di.args.size()==2){
                    auto cR=constantValues.find(di.args[1]);
                    if(cR!=constantValues.end()&&cR->second>0&&cR->second<=1024){
                        for(std::size_t lpc=0;lpc<=dpc;++lpc){
                            if(fn.code[lpc].dest&&*fn.code[lpc].dest==di.args[0]&&
                               fn.code[lpc].op==NirOp::Load&&fn.code[lpc].text==vName){
                                isSelfInc=true;step=cR->second;break;
                            }
                        }
                    }
                }
            }
            if(!isSelfInc){ok=false;break;}
            std::uint64_t guardMax=std::numeric_limits<std::uint64_t>::max();
            for(std::size_t gpc=0;gpc<spc;++gpc){
                const auto& br=fn.code[gpc];
                if(br.op!=NirOp::JumpIfFalse||br.args.size()!=1||br.target<=spc)continue;
                for(std::size_t cpc=0;cpc<gpc;++cpc){
                    const auto& cmp=fn.code[cpc];
                    if(cmp.dest&&*cmp.dest==br.args[0]&&cmp.op==NirOp::Binary&&
                       (cmp.text=="<"||cmp.text=="<=")&&cmp.args.size()==2){
                        auto up=constantValues.find(cmp.args[1]);
                        if(up==constantValues.end()||up->second<=0)continue;
                        bool matchesVar=false;
                        for(std::size_t lpc=0;lpc<cpc;++lpc){
                            if(fn.code[lpc].dest&&*fn.code[lpc].dest==cmp.args[0]&&
                               fn.code[lpc].op==NirOp::Load&&fn.code[lpc].text==vName){
                                // Ensure no store to vName between lpc and spc other than nothing
                                bool written=false;
                                for(std::size_t xpc:spcs)if(xpc>lpc&&xpc<spc){written=true;break;}
                                // Also ensure no jump target skips the JumpIfFalse gpc into (gpc, spc]
                                bool jumpedIn=false;
                                for(std::size_t jpc=gpc+1;jpc<=spc;++jpc)if(jumpTargets[jpc]){jumpedIn=true;break;}
                                if(!written&&!jumpedIn){matchesVar=true;break;}
                            }
                        }
                        if(matchesVar){
                            const std::uint64_t incBound=static_cast<std::uint64_t>(up->second)+static_cast<std::uint64_t>(step);
                            guardMax=std::min(guardMax,incBound);
                        }
                    }
                }
            }
            if(guardMax==std::numeric_limits<std::uint64_t>::max()){ok=false;break;}
            bound=std::max(bound,guardMax);
        }
        if(ok)varMaxVal[vName]=bound;
    }
    std::vector<bool> localNonNeg=nonNegative;
    localNonNeg.resize(fn.nextReg,false);
    {
        std::vector<std::vector<std::size_t>> regDefPcs(fn.nextReg);
        for(std::size_t pc=0;pc<fn.code.size();++pc){
            if(fn.code[pc].dest&&*fn.code[pc].dest<regDefPcs.size())
                regDefPcs[*fn.code[pc].dest].push_back(pc);
        }
        auto unwrapCast=[&](Reg r)->Reg{
            for(int hop=0;hop<4;++hop){
                if(r>=regDefPcs.size()||regDefPcs[r].size()!=1)break;
                const auto& ci=fn.code[regDefPcs[r][0]];
                if(ci.op==NirOp::Cast&&ci.args.size()==1)r=ci.args[0];
                else break;
            }
            return r;
        };
        for(std::size_t backPc=0;backPc<fn.code.size();++backPc){
            const auto& back=fn.code[backPc];
            if(back.op!=NirOp::Jump||back.target>=backPc)continue;
            const std::size_t hdr=back.target;
            std::size_t brPc=hdr;
            for(std::size_t k=hdr;k<backPc;++k){
                if(fn.code[k].op==NirOp::JumpIfFalse&&fn.code[k].target>backPc){brPc=k;break;}
                if(fn.code[k].op==NirOp::Jump||fn.code[k].op==NirOp::JumpIfFalse)break;
            }
            if(brPc<=hdr||fn.code[brPc].args.size()!=1)continue;
            const Reg condR=fn.code[brPc].args[0];
            for(std::size_t cpc=hdr;cpc<brPc;++cpc){
                const auto& cmp=fn.code[cpc];
                if(!cmp.dest||*cmp.dest!=condR||cmp.op!=NirOp::Binary||
                   (cmp.text!="<"&&cmp.text!="<=")||cmp.args.size()!=2)continue;
                auto limIt=constantValues.find(cmp.args[1]);
                if(limIt==constantValues.end()||limIt->second<=0)continue;
                const Reg idxR=cmp.args[0];
                if(idxR>=regDefPcs.size()||regDefPcs[idxR].size()!=2)continue;
                const std::size_t d0=regDefPcs[idxR][0],d1=regDefPcs[idxR][1];
                if(d0>=hdr||d1<=brPc||d1>=backPc)continue;
                bool jumpedIn=false;
                for(std::size_t src=0;src<fn.code.size();++src){
                    if(src>brPc&&src<=backPc)continue;
                    const auto& jin=fn.code[src];
                    if((jin.op==NirOp::Jump||jin.op==NirOp::JumpIfFalse)&&
                       jin.target>brPc&&jin.target<=d1){jumpedIn=true;break;}
                }
                if(jumpedIn)continue;
                const auto& initIn=fn.code[d0];
                std::int64_t initVal=-1;
                if(auto cv=constantValues.find(idxR);cv!=constantValues.end())initVal=cv->second;
                else if(initIn.op==NirOp::Const){
                    if(auto v=std::get_if<std::int64_t>(&initIn.literal))initVal=*v;
                }else if(initIn.op==NirOp::Cast&&initIn.args.size()==1){
                    if(auto cv=constantValues.find(initIn.args[0]);cv!=constantValues.end())initVal=cv->second;
                }
                if(initVal<0||initVal>limIt->second)continue;
                const auto& stepIn=fn.code[d1];
                if(stepIn.op!=NirOp::Binary||stepIn.text!="+"||stepIn.args.size()!=2)continue;
                auto stepIt=constantValues.find(stepIn.args[1]);
                if(stepIt==constantValues.end()||stepIt->second<=0||stepIt->second>1024)continue;
                if(unwrapCast(stepIn.args[0])!=idxR)continue;
                const std::uint64_t bound=static_cast<std::uint64_t>(limIt->second)+static_cast<std::uint64_t>(stepIt->second);
                if(idxR<maxVal.size()){
                    maxVal[idxR]=std::min(maxVal[idxR],bound);
                    localNonNeg[idxR]=true;
                }
            }
        }
    }
    for(int pass=0;pass<6;++pass){
        bool upd=false;
        for(const auto& in:fn.code){
            if(!in.dest||*in.dest>=maxVal.size())continue;
            const Reg d=*in.dest;
            std::uint64_t cand=maxVal[d];
            bool candNN=localNonNeg[d];
            if(in.op==NirOp::Load&&!in.isVolatile){
                if(auto it=varMaxVal.find(in.text);it!=varMaxVal.end()){
                    cand=std::min(cand,it->second);
                    candNN=true;
                }
            }else if(in.op==NirOp::Cast&&in.args.size()==1){
                const Reg s=in.args[0];
                if(unsignedInteger(in.type.kind)&&in.type.size()<8){
                    const std::uint64_t cap=(in.type.size()==1)?255ULL:((in.type.size()==2)?65535ULL:4294967295ULL);
                    cand=std::min(cand,s<maxVal.size()?std::min(maxVal[s],cap):cap);
                    candNN=true;
                }else if(s<localNonNeg.size()&&localNonNeg[s]&&s<maxVal.size()&&
                         in.type.size()==8){
                    cand=std::min(cand,maxVal[s]);
                    candNN=true;
                }
            }else if(in.op==NirOp::Binary&&in.args.size()==2){
                const Reg a=in.args[0],b=in.args[1];
                const std::uint64_t ma=a<maxVal.size()?maxVal[a]:std::numeric_limits<std::uint64_t>::max();
                const std::uint64_t mb=b<maxVal.size()?maxVal[b]:std::numeric_limits<std::uint64_t>::max();
                const bool nna=(a<localNonNeg.size()&&localNonNeg[a]);
                const bool nnb=(b<localNonNeg.size()&&localNonNeg[b]);
                if(nna&&nnb){
                    if(in.text=="+"){
                        candNN=true;
                        if(ma<=std::numeric_limits<std::uint64_t>::max()-mb)
                            cand=std::min(cand,ma+mb);
                    }else if(in.text=="*"){
                        candNN=true;
                        if(ma==0||mb<=std::numeric_limits<std::uint64_t>::max()/ma)
                            cand=std::min(cand,ma*mb);
                    }else if(in.text=="%"&&mb>0&&mb<std::numeric_limits<std::uint64_t>::max()){
                        candNN=true;
                        cand=std::min(cand,mb-1);
                    }else if(in.text=="/"&&mb>=1){
                        candNN=true;
                        cand=std::min(cand,ma);
                    }else if(in.text=="&"){
                        candNN=true;
                        cand=std::min(cand,std::min(ma,mb));
                    }
                }
            }
            if(cand<maxVal[d]||candNN!=localNonNeg[d]){
                maxVal[d]=cand;localNonNeg[d]=candNN;upd=true;
            }
        }
        if(!upd)break;
    }

    // Track non-escaping StackAlloc arrays so LLVM/GCC see disjoint C arrays
    // m_<pc>[idx] without (uintptr_t) pointer-aliasing escapes.
    const std::size_t noAlloc=fn.code.size();
    std::vector<std::size_t> allocRoot(fn.nextReg,noAlloc);
    struct BindingInfo{std::size_t stores=0;std::size_t pc=0;Reg src=0;bool taken=false;};
    std::unordered_map<std::string,BindingInfo> varBindings;
    std::vector<bool> prefixBranch(fn.code.size()+1,false);
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        const auto& in=fn.code[pc];
        prefixBranch[pc+1]=prefixBranch[pc]||in.op==NirOp::Jump||in.op==NirOp::JumpIfFalse||
            in.op==NirOp::Return||in.op==NirOp::Throw;
        if(in.op==NirOp::StackAlloc&&in.dest&&definitions[*in.dest]==1&&(in.width%8==0||in.width>=8))
            allocRoot[*in.dest]=pc;
        if(in.op==NirOp::Store){
            auto& b=varBindings[in.text];
            ++b.stores;b.pc=pc;
            if(in.args.size()==1)b.src=in.args[0]; else b.stores=2;
        }
        if(in.op==NirOp::AddressOf)varBindings[in.text].taken=true;
    }
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        const auto& in=fn.code[pc];
        if(in.op==NirOp::Load&&in.dest&&definitions[*in.dest]==1&&!in.isVolatile){
            auto it=varBindings.find(in.text);
            if(it!=varBindings.end()&&it->second.stores==1&&!it->second.taken&&
               !prefixBranch[it->second.pc]&&pc>it->second.pc&&
               it->second.src<allocRoot.size()&&allocRoot[it->second.src]!=noAlloc){
                allocRoot[*in.dest]=allocRoot[it->second.src];
            }
        }
    }
    std::unordered_set<std::size_t> directAllocs;
    for(std::size_t pc=0;pc<fn.code.size();++pc)
        if(fn.code[pc].op==NirOp::StackAlloc&&fn.code[pc].dest&&allocRoot[*fn.code[pc].dest]==pc)
            directAllocs.insert(pc);

    std::unordered_map<Reg,std::pair<std::size_t,Reg>> directPtrs;
    std::vector<bool> skipDirectBaseLoad(fn.code.size(),false);
    // Record all use PCs for each register so we can verify straight-line idx safety.
    std::vector<std::vector<std::size_t>> regUsePcs(fn.nextReg);
    for(std::size_t pc=0;pc<fn.code.size();++pc)
        for(Reg a:fn.code[pc].args)if(a<regUsePcs.size())regUsePcs[a].push_back(pc);
    std::unordered_set<std::size_t> nonDirectAllocs;
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        const auto& in=fn.code[pc];
        for(std::size_t k=0;k<in.args.size();++k){
            const Reg r=in.args[k];
            if(r>=allocRoot.size()||allocRoot[r]==noAlloc)continue;
            const std::size_t root=allocRoot[r];
            if(in.op==NirOp::Store&&k==0){
                auto it=varBindings.find(in.text);
                if(it!=varBindings.end()&&it->second.stores==1&&!it->second.taken&&!prefixBranch[it->second.pc])
                    continue;
            }
            if(in.op==NirOp::PtrOffset&&k==0&&in.width==8&&in.args.size()==2&&in.dest&&
               definitions[*in.dest]==1&&in.args[1]<definitions.size()){
                bool idxSafe=(definitions[in.args[1]]==1);
                if(!idxSafe){
                    const Reg ptrReg=*in.dest;
                    const Reg idxReg=in.args[1];
                    idxSafe=!regUsePcs[ptrReg].empty();
                    for(std::size_t upc:regUsePcs[ptrReg]){
                        if(upc<=pc){idxSafe=false;break;}
                        for(std::size_t m=pc+1;m<=upc;++m){
                            const auto& mid=fn.code[m];
                            if(jumpTargets[m]||(m<upc&&(mid.op==NirOp::Jump||mid.op==NirOp::JumpIfFalse||mid.op==NirOp::Return||mid.op==NirOp::Throw))){
                                idxSafe=false;break;
                            }
                            if(m<upc&&mid.dest&&*mid.dest==idxReg){idxSafe=false;break;}
                        }
                        if(!idxSafe)break;
                    }
                }
                if(idxSafe){
                    directPtrs[*in.dest]=std::make_pair(root,in.args[1]);
                    continue;
                }
            }
            nonDirectAllocs.insert(root);
        }
    }
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        const auto& in=fn.code[pc];
        for(std::size_t k=0;k<in.args.size();++k){
            auto it=directPtrs.find(in.args[k]);
            if(it==directPtrs.end())continue;
            if(!((in.op==NirOp::LoadMemory&&k==0&&in.width==8)||
                 (in.op==NirOp::StoreMemory&&k==0&&in.width==8)))
                nonDirectAllocs.insert(it->second.first);
        }
    }
    for(std::size_t bad:nonDirectAllocs)directAllocs.erase(bad);
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        const auto& in=fn.code[pc];
        if(in.op==NirOp::Store&&!in.args.empty()&&in.args[0]<allocRoot.size()&&
           directAllocs.count(allocRoot[in.args[0]]))
            skipDirectBaseLoad[pc]=true;
        if(in.op==NirOp::Load&&in.dest&&*in.dest<allocRoot.size()&&
           directAllocs.count(allocRoot[*in.dest]))
            skipDirectBaseLoad[pc]=true;
    }

    std::vector<bool> regUsed(fn.nextReg,false);
    for(const auto& in:fn.code){
        if(in.dest&&*in.dest<regUsed.size())regUsed[*in.dest]=true;
        for(Reg a:in.args)if(a<regUsed.size())regUsed[a]=true;
    }

    if(!forceStatic&&!fn.sectionName.empty()){
        out<<"#if defined(__GNUC__) || defined(__clang__)\n__attribute__((section("<<quote(fn.sectionName)<<")))\n#endif\n";
    }
    if(forceStatic||!fn.isExport)out<<"static ";
    out<<"uint64_t "<<symbol<<"(";
    if(fn.params.empty())out<<"void";
    for(std::size_t i=0;i<fn.params.size();++i){
        if(i)out<<", ";
        out<<"uint64_t p"<<i;
    }
    out<<"){\n uint64_t r_dummy=0;\n (void)r_dummy;\n";
    for(std::uint32_t r=0;r<fn.nextReg;++r)
        if(regUsed[r])out<<" uint64_t r_"<<r<<"=0;\n";
    for(std::size_t v=0;v<vars.size();++v)
        out<<" uint64_t v_"<<v<<"=0;\n";
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        const auto& in=fn.code[pc];
        if(in.op==NirOp::StackAlloc){
            out<<" _Alignas(64) uint64_t m_"<<pc<<"["<<std::max<std::size_t>((in.width+7)/8,1)<<"];\n";
            if(!directAllocs.count(pc)||in.width<=4096)
                out<<" memset(m_"<<pc<<", 0, sizeof(m_"<<pc<<"));\n";
        }else if(in.op==NirOp::MakeSlice){
            out<<" uint64_t s_"<<pc<<"[2]={0};\n";
        }
    }
    for(std::size_t i=0;i<fn.params.size();++i){
        if(i<fn.paramTypes.size()&&fn.paramTypes[i].kind==TypeKind::Record){
            const auto& t=fn.paramTypes[i];
            out<<" _Alignas("<<t.alignment()<<") unsigned char arg_copy_"<<i<<"["<<t.size()<<"];\n";
            out<<" if(NQ_UNLIKELY(!p"<<i<<"))nq_trap();\n";
            out<<" memcpy(arg_copy_"<<i<<",(const void*)(uintptr_t)p"<<i<<","<<t.size()<<");\n";
            out<<" v_"<<vars.at(fn.params[i])<<"=(uint64_t)(uintptr_t)arg_copy_"<<i<<";\n";
        }else out<<" v_"<<vars.at(fn.params[i])<<"=p"<<i<<";\n";
    }
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        const auto& in=fn.code[pc];const auto dst=in.dest?reg(*in.dest):"r_dummy";
        const TypeKind srcKind=!in.args.empty()&&in.args[0]<fn.registerTypes.size()?
            fn.registerTypes[in.args[0]].kind:TypeKind::Unknown;
        const auto lhs=args(in,0),rhs=args(in,1);
        out<<"L"<<pc<<":;\n";
        switch(in.op){
        case NirOp::Const:
            if(in.dest&&*in.dest<fn.registerTypes.size()&&fn.registerTypes[*in.dest].kind==TypeKind::Float){
                if(auto v=std::get_if<double>(&in.literal))
                    out<<" "<<dst<<"=nq_bits("<<std::setprecision(17)<<*v<<");\n";
                else if(auto v=std::get_if<std::int64_t>(&in.literal))
                    out<<" "<<dst<<"=nq_bits((double)"<<*v<<");\n";
                else if(auto v=std::get_if<bool>(&in.literal))
                    out<<" "<<dst<<"=nq_bits("<<(*v?"1.0":"0.0")<<");\n";
            }else{
                if(auto v=std::get_if<std::int64_t>(&in.literal))
                    out<<" "<<dst<<"=UINT64_C("<<static_cast<std::uint64_t>(*v)<<");\n";
                else if(auto v=std::get_if<bool>(&in.literal))
                    out<<" "<<dst<<"=UINT64_C("<<(*v?1:0)<<");\n";
                else if(auto v=std::get_if<double>(&in.literal))
                    out<<" "<<dst<<"=nq_bits("<<std::setprecision(17)<<*v<<");\n";
                else if(auto v=std::get_if<std::string>(&in.literal)){
                    if(v->find('\0')!=std::string::npos){
                        diagnostics.error("NQR-C8205",{},"portable native strings cannot contain embedded NUL bytes");return false;
                    }
                    out<<" "<<dst<<"=(uint64_t)(uintptr_t)"<<quote(*v)<<";\n";
                }
                else if(std::holds_alternative<std::monostate>(in.literal)){
                    out<<" "<<dst<<"=UINT64_C(0);\n";
                }
            }
            break;
        case NirOp::Store:
            if(skipDirectBaseLoad[pc])out<<" (void)0;\n";
            else out<<" v_"<<vars.at(in.text)<<"="<<lhs<<";\n";
            break;
        case NirOp::Load:
            if(skipDirectBaseLoad[pc])out<<" (void)0;\n";
            else out<<" "<<dst<<"=v_"<<vars.at(in.text)<<";\n";
            break;
        case NirOp::Unary:
            if(in.text=="!")out<<" "<<dst<<"=!"<<lhs<<";\n";
            else if(in.text=="~")out<<" "<<dst<<"=(uint64_t)(~"<<lhs<<");\n";
            else if(srcKind==TypeKind::Float)out<<" "<<dst<<"=nq_bits(-nq_double("<<lhs<<"));\n";
            else out<<" "<<dst<<"=UINT64_C(0)-"<<lhs<<";\n";
            if(in.type.isInteger()&&in.type.size()<8)
                out<<" "<<dst<<"=nq_narrow("<<dst<<","<<(in.type.size()*8)<<","<<(unsignedInteger(in.type.kind)?0:1)<<");\n";
            break;
        case NirOp::Binary:{
            const bool floating=srcKind==TypeKind::Float;
            const bool isUnsigned=unsignedInteger(srcKind);
            if(in.text=="+"&&srcKind==TypeKind::String&&in.args.size()==2&&
               in.args[1]<fn.registerTypes.size()&&fn.registerTypes[in.args[1]].kind==TypeKind::String){
                out<<" "<<dst<<"=nq_concat("<<lhs<<","<<rhs<<");\n";
                break;
            }
            if(allowStringEquality&&(in.text=="=="||in.text=="!=")&&srcKind==TypeKind::String&&in.args.size()==2&&
               in.args[1]<fn.registerTypes.size()&&fn.registerTypes[in.args[1]].kind==TypeKind::String){
                out<<" "<<dst<<"="<<(in.text=="!="?"!nq_str_eq(":"nq_str_eq(")<<lhs<<","<<rhs<<");\n";
                break;
            }
            if(in.text=="&&"||in.text=="||"){
                out<<" "<<dst<<"=(("<<lhs<<"!=0)"<<in.text<<"("<<rhs<<"!=0));\n";
                break;
            }
            const bool comp=in.text=="=="||in.text=="!="||in.text=="<"||
                            in.text=="<="||in.text==">"||in.text==">=";
            if(floating){
                if(in.text=="%"){diagnostics.error("NQR-C8203",{},"portable C backend does not support float remainder");return false;}
                out<<" "<<dst<<"=";
                if(!comp)out<<"nq_bits(";
                out<<"(nq_double("<<lhs<<") "<<in.text<<" nq_double("<<rhs<<"))";
                if(!comp)out<<")";
                out<<";\n";
            }else if(in.text=="/"||in.text=="%"){
                const bool nonNegDiv = isUnsigned ||
                    (in.args[0]<localNonNeg.size()&&localNonNeg[in.args[0]]&&
                     ((in.args[1]<localNonNeg.size()&&localNonNeg[in.args[1]])||
                      (constantValues.count(in.args[1])&&constantValues.at(in.args[1])>0)));
                const bool u32Div = nonNegDiv &&
                    in.args[0]<maxVal.size()&&maxVal[in.args[0]]<=4294967295ULL&&
                    in.args[1]<maxVal.size()&&maxVal[in.args[1]]<=4294967295ULL;
                if(u32Div){
                    if(constantValues.count(in.args[1])&&constantValues.at(in.args[1])>0){
                        out<<" "<<dst<<"=(uint64_t)((uint32_t)"<<lhs<<" "<<in.text<<" UINT32_C("<<constantValues.at(in.args[1])<<"));\n";
                    }else{
                        out<<" { uint32_t _nq_d=(uint32_t)"<<rhs<<"; if(NQ_UNLIKELY(_nq_d==0))nq_arithmetic_trap(); "
                           <<dst<<"=(uint64_t)((uint32_t)"<<lhs<<" "<<in.text<<" _nq_d); }\n";
                    }
                }else{
                    out<<" "<<dst<<"=nq_div("<<lhs<<","<<rhs<<","<<(nonNegDiv?1:0)<<","<<(in.text=="%"?1:0)<<");\n";
                }
            }else if(in.text=="*"){
                const bool u32Mul =
                    in.args[0]<localNonNeg.size()&&localNonNeg[in.args[0]]&&
                    in.args[1]<localNonNeg.size()&&localNonNeg[in.args[1]]&&
                    in.args[0]<maxVal.size()&&maxVal[in.args[0]]<=4294967295ULL&&
                    in.args[1]<maxVal.size()&&maxVal[in.args[1]]<=4294967295ULL;
                if(u32Mul)
                    out<<" "<<dst<<"=((uint64_t)(uint32_t)"<<lhs<<"*(uint64_t)(uint32_t)"<<rhs<<");\n";
                else
                    out<<" "<<dst<<"=("<<lhs<<" * "<<rhs<<");\n";
            }else if(in.text=="<<"||in.text==">>"){
                out<<" "<<dst<<"=("<<((in.text==">>"&&!isUnsigned)?"(uint64_t)((int64_t)":"(uint64_t)(")<<lhs<<" "<<in.text<<" ((uint64_t)"<<rhs<<"&63ULL)));\n";
            }else{
                const std::string cast=isUnsigned?"(uint64_t)":"(int64_t)";
                out<<" "<<dst<<"=";
                if(comp)out<<"("<<cast<<lhs<<" "<<in.text<<" "<<cast<<rhs<<")";
                else out<<"("<<lhs<<" "<<in.text<<" "<<rhs<<")";
                out<<";\n";
            }
            if(!comp&&in.type.isInteger()&&in.type.size()<8)
                out<<" "<<dst<<"=nq_narrow("<<dst<<","<<(in.type.size()*8)<<","<<(unsignedInteger(in.type.kind)?0:1)<<");\n";
            break;
        }
        case NirOp::Cast:{
            const TypeKind target=in.type.kind;
            if(target==TypeKind::Float){
                if(srcKind==TypeKind::Float)out<<" "<<dst<<"="<<lhs<<";\n";
                else out<<" "<<dst<<"=nq_bits((double)("<<(unsignedInteger(srcKind)?"uint64_t":"int64_t")<<")"<<lhs<<");\n";
            }else if(srcKind==TypeKind::Float){
                out<<" "<<dst<<"=nq_from_float("<<lhs<<","<<(in.type.size()*8)<<","<<(unsignedInteger(target)?1:0)<<");\n";
            }else if(target==TypeKind::Bool){
                out<<" "<<dst<<"=(uint64_t)("<<lhs<<"!=0);\n";
            }else if(target==TypeKind::Pointer||srcKind==TypeKind::Pointer||
                     (in.type.size()==8 && srcKind==target)){
                out<<" "<<dst<<"="<<lhs<<";\n";
            }else{
                out<<" "<<dst<<"=nq_narrow("<<lhs<<","<<(in.type.size()*8)<<","<<(unsignedInteger(target)?0:1)<<");\n";
            }
            break;
        }
        case NirOp::Call:case NirOp::EffectCall:
            if(in.text=="print"){
                int type=-1;
                if(supportedScalar(srcKind)){
                    if(srcKind==TypeKind::String)type=4;
                    else if(srcKind==TypeKind::Bool)type=2;
                    else if(srcKind==TypeKind::Float)type=3;
                    else if(unsignedInteger(srcKind))type=0;
                    else type=0;
                }
                if(type<0){diagnostics.error("NQR-C8206",{},"portable C print supports scalar int/bool/float/string only");return false;}
                out<<" nq_print("<<lhs<<","<<type<<");\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="textLength"){
                out<<" "<<dst<<"=(uint64_t)(("<<lhs<<")?strlen((const char*)(uintptr_t)"<<lhs<<"):0);\n";
            }else if(in.text=="clockMillis"){
                out<<" "<<dst<<"=nq_clock_millis();\n";
            }else if(isInterpolationCall(in.text)){
                if(in.text=="nq_internal_interp_join")
                    out<<" "<<dst<<"=nq_interp_join("<<lhs<<","<<rhs<<");\n";
                else {
                    const int kind=in.text=="nq_internal_interp_u64"?1:in.text=="nq_internal_interp_bool"?2:in.text=="nq_internal_interp_float"?3:0;
                    out<<" "<<dst<<"=nq_interp_format("<<lhs<<","<<kind<<");\n";
                }
            }else if(isListRuntimeCall(in.text)){
                out<<" "<<dst<<"="<<in.text<<"(";
                for(std::size_t i=0;i<in.args.size();++i){if(i)out<<",";out<<args(in,i);}
                out<<");\n";
            }else{
                const auto* provider=nativeAbiProvider(in.text);
                auto fit=fnMap.find(in.text);
                const NirFunction* callee=(fit!=fnMap.end())?fit->second:nullptr;
                const bool customCAbi=!provider&&callee&&callee->isExtern&&callee->abiName=="C";
                const bool voidNative=(provider&&provider->declaration&&
                    std::string(provider->declaration).rfind("void ",0)==0)||
                    (customCAbi&&callee->resultType.kind==TypeKind::Void);
                out<<" ";
                if(!voidNative){
                    out<<dst<<"=";
                    if(provider&&provider->resultCast)out<<provider->resultCast;
                }
                if(customCAbi&&!voidNative){
                    std::ostringstream callExpr;
                    callExpr<<symbols.at(in.text)<<"(";
                    for(std::size_t i=0;i<in.args.size();++i){
                        if(i)callExpr<<",";
                        Type pt;
                        if(i<callee->paramTypes.size())pt=callee->paramTypes[i];
                        callExpr<<cAbiFromU64(pt,args(in,i));
                    }
                    callExpr<<")";
                    out<<cAbiToU64(callee->resultType,callExpr.str())<<";\n";
                }else{
                    out<<symbols.at(in.text)<<"(";
                    for(std::size_t i=0;i<in.args.size();++i){
                        if(i)out<<",";
                        if(customCAbi){
                            Type pt;
                            if(i<callee->paramTypes.size())pt=callee->paramTypes[i];
                            out<<cAbiFromU64(pt,args(in,i));
                        }else{
                            if(provider&&i<provider->argumentCasts.size()&&provider->argumentCasts[i]&&
                               provider->argumentCasts[i][0])out<<provider->argumentCasts[i];
                            out<<args(in,i);
                        }
                    }
                    out<<");\n";
                }
                if(voidNative&&in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }
            break;
        case NirOp::Jump:out<<" goto L"<<in.target<<";\n";break;
        case NirOp::JumpIfFalse:out<<" if(!"<<lhs<<")goto L"<<in.target<<";\n";break;
        case NirOp::Return:out<<" return "<<(in.args.empty()?"UINT64_C(0)":lhs)<<";\n";break;
        case NirOp::Try:
            out<<" if((int64_t)"<<lhs<<"<0)return "<<lhs<<";\n";
            out<<" "<<dst<<"="<<lhs<<";\n";
            break;
        case NirOp::Throw:
            out<<" { int64_t _nq_throw=(int64_t)"<<lhs<<"; return (uint64_t)(_nq_throw<0?_nq_throw:-(_nq_throw+1)); }\n";
            break;
        case NirOp::Nop:out<<" (void)0;\n";break;
        case NirOp::StackAlloc:
            if(directAllocs.count(pc))out<<" (void)0;\n";
            else out<<" "<<dst<<"=(uint64_t)(uintptr_t)m_"<<pc<<";\n";
            break;
        case NirOp::PtrOffset:
            if(in.dest&&directPtrs.count(*in.dest)&&directAllocs.count(directPtrs.at(*in.dest).first))
                out<<" (void)0;\n";
            else if(in.args.size()==1)
                out<<" "<<dst<<"=(uint64_t)(uintptr_t)((char*)(uintptr_t)"<<lhs<<"+"<<in.target<<");\n";
            else
                out<<" "<<dst<<"=(uint64_t)(uintptr_t)((char*)(uintptr_t)"<<lhs<<"+((int64_t)"<<rhs<<"*"<<in.width<<"));\n";
            break;
        case NirOp::LoadMemory:
            if(in.width==8&&!in.args.empty()){
                auto dp=directPtrs.find(in.args[0]);
                if(dp!=directPtrs.end()&&directAllocs.count(dp->second.first)){
                    out<<" "<<dst<<"=m_"<<dp->second.first<<"[(uint64_t)"<<reg(dp->second.second)<<"];\n";
                    break;
                }
            }
            if(in.width==1)out<<" "<<dst<<"=*(const uint8_t*)(uintptr_t)"<<lhs<<";\n";
            else if(in.width==2)out<<" "<<dst<<"=*(const uint16_t*)(uintptr_t)"<<lhs<<";\n";
            else if(in.width==4)out<<" "<<dst<<"=*(const uint32_t*)(uintptr_t)"<<lhs<<";\n";
            else if(in.width==8)out<<" "<<dst<<"=*(const uint64_t*)(uintptr_t)"<<lhs<<";\n";
            else out<<" if(NQ_UNLIKELY(!"<<lhs<<"))nq_trap();\n "<<dst<<"="<<lhs<<";\n";
            // Narrow memory loads are bit patterns. Sign-extend signed values
            // according to the checked NIR result type before any 64-bit use.
            if(in.width<8&&in.type.isInteger()&&!unsignedInteger(in.type.kind))
                out<<" "<<dst<<"=nq_narrow("<<dst<<","<<(in.width*8)<<",1);\n";
            break;
        case NirOp::StoreMemory:
            if(in.width==8&&in.args.size()==2){
                auto dp=directPtrs.find(in.args[0]);
                if(dp!=directPtrs.end()&&directAllocs.count(dp->second.first)){
                    out<<" m_"<<dp->second.first<<"[(uint64_t)"<<reg(dp->second.second)<<"]="<<rhs<<";\n";
                    break;
                }
            }
            if(in.width==1)out<<" *(uint8_t*)(uintptr_t)"<<lhs<<"=(uint8_t)"<<rhs<<";\n";
            else if(in.width==2)out<<" *(uint16_t*)(uintptr_t)"<<lhs<<"=(uint16_t)"<<rhs<<";\n";
            else if(in.width==4)out<<" *(uint32_t*)(uintptr_t)"<<lhs<<"=(uint32_t)"<<rhs<<";\n";
            else if(in.width==8)out<<" *(uint64_t*)(uintptr_t)"<<lhs<<"="<<rhs<<";\n";
            else out<<" if(NQ_UNLIKELY(!"<<lhs<<"||!"<<rhs<<"))nq_trap();\n memcpy((void*)(uintptr_t)"<<lhs<<",(const void*)(uintptr_t)"<<rhs<<","<<in.width<<");\n";
            break;
        case NirOp::CheckBounds:
            out<<" if(NQ_UNLIKELY((uint64_t)"<<lhs<<">=(uint64_t)"<<rhs<<"))nq_bounds_trap((uint64_t)"<<lhs<<",(uint64_t)"<<rhs<<");\n";
            break;
        case NirOp::CheckNonNull:
            out<<" if(NQ_UNLIKELY(!"<<lhs<<"))nq_trap();\n";
            break;
        case NirOp::AddressOf:
            out<<" "<<dst<<"=(uint64_t)(uintptr_t)&v_"<<vars.at(in.text)<<";\n";
            break;
        case NirOp::MakeSlice:
            out<<" if(NQ_UNLIKELY((uint64_t)"<<rhs<<">INT64_MAX || (uint64_t)"<<rhs<<">SIZE_MAX/"<<std::max<std::size_t>(1,in.width)<<" || ("<<rhs<<" && !"<<lhs<<")))nq_trap();\n";
            out<<" s_"<<pc<<"[0]="<<lhs<<"; s_"<<pc<<"[1]="<<rhs<<";\n";
            out<<" "<<dst<<"=(uint64_t)(uintptr_t)s_"<<pc<<";\n";
            break;
        case NirOp::SliceData:
            out<<" "<<dst<<"=*(const uint64_t*)(uintptr_t)"<<lhs<<";\n";
            break;
        case NirOp::SliceLen:
            out<<" "<<dst<<"=*(const uint64_t*)((uintptr_t)"<<lhs<<"+8);\n";
            break;
        case NirOp::AtomicLoad:{
            const char* t=(in.width==1?"uint8_t":(in.width==2?"uint16_t":(in.width==4?"uint32_t":"uint64_t")));
            const char* mo=(in.text=="relaxed"?"__ATOMIC_RELAXED":(in.text=="acquire"?"__ATOMIC_ACQUIRE":"__ATOMIC_SEQ_CST"));
            out<<" "<<dst<<"=(uint64_t)__atomic_load_n((const volatile "<<t<<"*)(uintptr_t)"<<lhs<<", "<<mo<<");\n";
            break;
        }
        case NirOp::AtomicStore:{
            const char* t=(in.width==1?"uint8_t":(in.width==2?"uint16_t":(in.width==4?"uint32_t":"uint64_t")));
            const char* mo=(in.text=="relaxed"?"__ATOMIC_RELAXED":(in.text=="release"?"__ATOMIC_RELEASE":"__ATOMIC_SEQ_CST"));
            out<<" __atomic_store_n((volatile "<<t<<"*)(uintptr_t)"<<lhs<<", ("<<t<<")"<<rhs<<", "<<mo<<");\n";
            break;
        }
        case NirOp::AtomicExchange:{
            const char* t=(in.width==1?"uint8_t":(in.width==2?"uint16_t":(in.width==4?"uint32_t":"uint64_t")));
            out<<" "<<dst<<"=(uint64_t)__atomic_exchange_n((volatile "<<t<<"*)(uintptr_t)"<<lhs<<", ("<<t<<")"<<rhs<<", __ATOMIC_SEQ_CST);\n";
            break;
        }
        case NirOp::AtomicCompareExchange:{
            const char* t=(in.width==1?"uint8_t":(in.width==2?"uint16_t":(in.width==4?"uint32_t":"uint64_t")));
            out<<" { "<<t<<" _nq_exp=("<<t<<")"<<rhs<<"; __atomic_compare_exchange_n((volatile "<<t<<"*)(uintptr_t)"<<lhs
               <<", &_nq_exp, ("<<t<<")"<<args(in,2)<<", 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); "<<dst<<"=(uint64_t)_nq_exp; }\n";
            break;
        }
        case NirOp::AtomicFence:{
            const char* mo=(in.text=="acquire"?"__ATOMIC_ACQUIRE":(in.text=="release"?"__ATOMIC_RELEASE":(in.text=="acq_rel"?"__ATOMIC_ACQ_REL":"__ATOMIC_SEQ_CST")));
            out<<" __atomic_thread_fence("<<mo<<");\n";
            break;
        }
        case NirOp::Intrinsic:
            if(in.text=="atomic.fetch_add"||in.text=="atomic.fetch_sub"||in.text=="atomic.fetch_and"||
               in.text=="atomic.fetch_or"||in.text=="atomic.fetch_xor"){
                const char* t=(in.width==1?"uint8_t":(in.width==2?"uint16_t":(in.width==4?"uint32_t":"uint64_t")));
                const char* op=(in.text=="atomic.fetch_add"?"__atomic_fetch_add":
                               (in.text=="atomic.fetch_sub"?"__atomic_fetch_sub":
                               (in.text=="atomic.fetch_and"?"__atomic_fetch_and":
                               (in.text=="atomic.fetch_or"?"__atomic_fetch_or":"__atomic_fetch_xor"))));
                out<<" "<<dst<<"=(uint64_t)"<<op<<"((volatile "<<t<<"*)(uintptr_t)"<<lhs<<", ("<<t<<")"<<rhs<<", __ATOMIC_SEQ_CST);\n";
            }else if(in.text=="x86.pause"){
                out<<"#if defined(__x86_64__) || defined(__i386__)\n __asm__ __volatile__(\"pause\");\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="x86.nop"){
                out<<"#if defined(__x86_64__) || defined(__i386__)\n __asm__ __volatile__(\"nop\");\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="x86.rdtsc"||in.text=="x86.rdtscp"){
                const char* insn=in.text=="x86.rdtscp"?"rdtscp":"rdtsc";
                out<<"#if defined(__x86_64__) || defined(__i386__)\n { uint32_t _lo=0,_hi=0; __asm__ __volatile__(\""<<insn<<"\":\"=a\"(_lo),\"=d\"(_hi)"<<(in.text=="x86.rdtscp"?":\"rcx\"":"")<<"); "<<(in.dest?(dst+"=((uint64_t)_hi<<32)|_lo;"):"")<<" }\n#else\n"<<(in.dest?(" "+dst+"=UINT64_C(0);\n"):"")<<"#endif\n";
            }else if(in.text=="x86.cpuid_eax"||in.text=="x86.cpuid_ebx"||in.text=="x86.cpuid_ecx"||in.text=="x86.cpuid_edx"){
                const char* pick=in.text=="x86.cpuid_eax"?"_a":(in.text=="x86.cpuid_ebx"?"_b":(in.text=="x86.cpuid_ecx"?"_c":"_d"));
                out<<"#if defined(__x86_64__) || defined(__i386__)\n { uint32_t _a=(uint32_t)"<<lhs<<",_b=0,_c=(uint32_t)"<<rhs<<",_d=0; __asm__ __volatile__(\"cpuid\":\"=a\"(_a),\"=b\"(_b),\"=c\"(_c),\"=d\"(_d):\"a\"(_a),\"c\"(_c)); "<<(in.dest?(dst+"=(uint64_t)"+pick+";"):"")<<" }\n#else\n"<<(in.dest?(" "+dst+"=UINT64_C(0);\n"):"")<<"#endif\n";
            }else if(in.text=="x86.halt"){
                out<<"#if defined(__x86_64__) || defined(__i386__)\n __asm__ __volatile__(\"hlt\");\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="x86.cli"||in.text=="x86.sti"||in.text=="x86.ud2"||in.text=="x86.wbinvd"){
                const char* insn=in.text=="x86.cli"?"cli":(in.text=="x86.sti"?"sti":(in.text=="x86.ud2"?"ud2":"wbinvd"));
                out<<"#if defined(__x86_64__) || defined(__i386__)\n __asm__ __volatile__(\""<<insn<<"\" ::: \"memory\");\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="x86.invlpg"||in.text=="x86.clflush"){
                const char* insn=in.text=="x86.invlpg"?"invlpg (%0)":"clflush (%0)";
                out<<"#if defined(__x86_64__) || defined(__i386__)\n __asm__ __volatile__(\""<<insn<<"\" : : \"r\"((const void*)(uintptr_t)"<<lhs<<") : \"memory\");\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="x86.in8"){
                out<<"#if defined(__x86_64__) || defined(__i386__)\n { uint8_t _v=0; __asm__ __volatile__(\"inb %w1, %0\":\"=a\"(_v):\"Nd\"((uint16_t)"<<lhs<<")); "<<(in.dest?(dst+"=(uint64_t)_v;"):"")<<" }\n#else\n"<<(in.dest?(" "+dst+"=UINT64_C(0);\n"):"")<<"#endif\n";
            }else if(in.text=="x86.in16"){
                out<<"#if defined(__x86_64__) || defined(__i386__)\n { uint16_t _v=0; __asm__ __volatile__(\"inw %w1, %0\":\"=a\"(_v):\"Nd\"((uint16_t)"<<lhs<<")); "<<(in.dest?(dst+"=(uint64_t)_v;"):"")<<" }\n#else\n"<<(in.dest?(" "+dst+"=UINT64_C(0);\n"):"")<<"#endif\n";
            }else if(in.text=="x86.in32"){
                out<<"#if defined(__x86_64__) || defined(__i386__)\n { uint32_t _v=0; __asm__ __volatile__(\"inl %w1, %0\":\"=a\"(_v):\"Nd\"((uint16_t)"<<lhs<<")); "<<(in.dest?(dst+"=(uint64_t)_v;"):"")<<" }\n#else\n"<<(in.dest?(" "+dst+"=UINT64_C(0);\n"):"")<<"#endif\n";
            }else if(in.text=="x86.out8"){
                out<<"#if defined(__x86_64__) || defined(__i386__)\n __asm__ __volatile__(\"outb %0, %w1\"::\"a\"((uint8_t)"<<rhs<<"),\"Nd\"((uint16_t)"<<lhs<<"));\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="x86.out16"){
                out<<"#if defined(__x86_64__) || defined(__i386__)\n __asm__ __volatile__(\"outw %0, %w1\"::\"a\"((uint16_t)"<<rhs<<"),\"Nd\"((uint16_t)"<<lhs<<"));\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="x86.out32"){
                out<<"#if defined(__x86_64__) || defined(__i386__)\n __asm__ __volatile__(\"outl %0, %w1\"::\"a\"((uint32_t)"<<rhs<<"),\"Nd\"((uint16_t)"<<lhs<<"));\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="x86.read_cr0"||in.text=="x86.read_cr2"||in.text=="x86.read_cr3"||in.text=="x86.read_cr4"){
                const char* cr=in.text=="x86.read_cr0"?"cr0":(in.text=="x86.read_cr2"?"cr2":(in.text=="x86.read_cr3"?"cr3":"cr4"));
                out<<"#if defined(__x86_64__)\n { uint64_t _v=0; __asm__ __volatile__(\"mov %%"<<cr<<", %0\":\"=r\"(_v)); "<<(in.dest?(dst+"=_v;"):"")<<" }\n#else\n"<<(in.dest?(" "+dst+"=UINT64_C(0);\n"):"")<<"#endif\n";
            }else if(in.text=="x86.write_cr3"){
                out<<"#if defined(__x86_64__)\n __asm__ __volatile__(\"mov %0, %%cr3\"::\"r\"((uint64_t)"<<lhs<<"):\"memory\");\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="x86.rdmsr"){
                out<<"#if defined(__x86_64__) || defined(__i386__)\n { uint32_t _lo=0,_hi=0; __asm__ __volatile__(\"rdmsr\":\"=a\"(_lo),\"=d\"(_hi):\"c\"((uint32_t)"<<lhs<<")); "<<(in.dest?(dst+"=((uint64_t)_hi<<32)|_lo;"):"")<<" }\n#else\n"<<(in.dest?(" "+dst+"=UINT64_C(0);\n"):"")<<"#endif\n";
            }else if(in.text=="x86.wrmsr"){
                out<<"#if defined(__x86_64__) || defined(__i386__)\n { uint64_t _v="<<rhs<<"; __asm__ __volatile__(\"wrmsr\"::\"c\"((uint32_t)"<<lhs<<"),\"a\"((uint32_t)_v),\"d\"((uint32_t)(_v>>32)):\"memory\"); }\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="compiler.fence"){
                out<<" __atomic_signal_fence(__ATOMIC_SEQ_CST);\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="cpu.mfence"||in.text=="cpu.lfence"||in.text=="cpu.sfence"){
                const char* insn=in.text=="cpu.mfence"?"mfence":(in.text=="cpu.lfence"?"lfence":"sfence");
                out<<"#if defined(__x86_64__) || defined(__i386__)\n __asm__ __volatile__(\""<<insn<<"\" ::: \"memory\");\n#else\n __atomic_thread_fence(__ATOMIC_SEQ_CST);\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="cpu.prefetch"){
                out<<"#if defined(__GNUC__) || defined(__clang__)\n __builtin_prefetch((const void*)(uintptr_t)"<<lhs<<", 0, 3);\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }else if(in.text=="cpu.popcnt"){
                out<<"#if defined(__GNUC__) || defined(__clang__)\n "<<dst<<"=(uint64_t)__builtin_popcountll((unsigned long long)"<<lhs<<");\n#else\n { uint64_t _x="<<lhs<<",_c=0; while(_x){_x&=_x-1;++_c;} "<<dst<<"=_c; }\n#endif\n";
            }else if(in.text=="cpu.clz"){
                out<<"#if defined(__GNUC__) || defined(__clang__)\n { uint64_t _x="<<lhs<<"; "<<dst<<"=_x?(uint64_t)__builtin_clzll((unsigned long long)_x):UINT64_C(64); }\n#else\n { uint64_t _x="<<lhs<<",_c=0; if(!_x)_c=64; else while(!(_x&(UINT64_C(1)<<63))){_x<<=1;++_c;} "<<dst<<"=_c; }\n#endif\n";
            }else if(in.text=="cpu.ctz"){
                out<<"#if defined(__GNUC__) || defined(__clang__)\n { uint64_t _x="<<lhs<<"; "<<dst<<"=_x?(uint64_t)__builtin_ctzll((unsigned long long)_x):UINT64_C(64); }\n#else\n { uint64_t _x="<<lhs<<",_c=0; if(!_x)_c=64; else while(!(_x&1)){_x>>=1;++_c;} "<<dst<<"=_c; }\n#endif\n";
            }else if(in.text=="cpu.bswap32"){
                out<<"#if defined(__GNUC__) || defined(__clang__)\n "<<dst<<"=(uint64_t)__builtin_bswap32((uint32_t)"<<lhs<<");\n#else\n { uint32_t _x=(uint32_t)"<<lhs<<"; "<<dst<<"=(uint64_t)(((_x&0xFFu)<<24)|((_x&0xFF00u)<<8)|((_x&0xFF0000u)>>8)|((_x&0xFF000000u)>>24)); }\n#endif\n";
            }else if(in.text=="cpu.bswap64"){
                out<<"#if defined(__GNUC__) || defined(__clang__)\n "<<dst<<"=(uint64_t)__builtin_bswap64((uint64_t)"<<lhs<<");\n#else\n { uint64_t _x="<<lhs<<"; "<<dst<<"=((_x&0xFFULL)<<56)|((_x&0xFF00ULL)<<40)|((_x&0xFF0000ULL)<<24)|((_x&0xFF000000ULL)<<8)|((_x&0xFF00000000ULL)>>8)|((_x&0xFF0000000000ULL)>>24)|((_x&0xFF000000000000ULL)>>40)|((_x&0xFF00000000000000ULL)>>56); }\n#endif\n";
            }else if(in.text=="cpu.rotl64"){
                out<<" { uint64_t _x="<<lhs<<"; unsigned _s=(unsigned)("<<rhs<<"&63u); "<<dst<<"=_s?((_x<<_s)|(_x>>(64-_s))):_x; }\n";
            }else if(in.text=="cpu.rotr64"){
                out<<" { uint64_t _x="<<lhs<<"; unsigned _s=(unsigned)("<<rhs<<"&63u); "<<dst<<"=_s?((_x>>_s)|(_x<<(64-_s))):_x; }\n";
            }else if(in.text.rfind("arm.",0)==0){
                const char* insn=in.text=="arm.wfi"?"wfi":(in.text=="arm.wfe"?"wfe":(in.text=="arm.sev"?"sev":(in.text=="arm.dmb"?"dmb ish":(in.text=="arm.dsb"?"dsb ish":(in.text=="arm.isb"?"isb":"yield")))));
                out<<"#if defined(__aarch64__)\n __asm__ __volatile__(\""<<insn<<"\" ::: \"memory\");\n#endif\n";
                if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            }
            break;
        case NirOp::InlineAsm:
            if(in.isVolatile) out<<" __asm__ __volatile__("<<quote(in.text)<<" ::: \"memory\");\n";
            else out<<" __asm__ __volatile__("<<quote(in.text)<<");\n";
            if(in.dest)out<<" "<<dst<<"=UINT64_C(0);\n";
            break;
        default:break;
        }
    }
    out<<"L"<<fn.code.size()<<":;\n return UINT64_C(0);\n}\n";
    return true;
}
} // namespace

std::vector<std::string> PortableCBackend::requiredLibraries(const NirProgram& program){
    return requiredNativeLibraries(program);
}

bool PortableCBackend::emitSource(const NirProgram& program,
    const std::filesystem::path& output,Diagnostics& diagnostics,bool freestanding,bool allowStringEquality) const{
    if(!program.entry.partitions.empty()){
        diagnostics.error("NQR-PGAS301",{},"portable C backend does not yet lower @partition arrays to remote addresses; refusing local execution",
            "select a distributed backend or remove the @partition attribute");
        return false;
    }
    for(const auto& fn:program.functions)if(!fn.partitions.empty()){
        diagnostics.error("NQR-PGAS301",{},"portable C backend does not yet lower @partition arrays to remote addresses; refusing local execution",
            "select a distributed backend or remove the @partition attribute");
        return false;
    }
    std::unordered_set<std::string> calledFunctions;
    auto collectCalls=[&](const NirFunction& f){
        for(const auto& ins:f.code)if(ins.op==NirOp::Call||ins.op==NirOp::EffectCall)calledFunctions.insert(ins.text);
    };
    collectCalls(program.entry);
    for(const auto& f:program.functions)collectCalls(f);
    if(freestanding){
        for(const auto& c:calledFunctions){
            if(isListRuntimeCall(c)||isInterpolationCall(c)||c.rfind("http",0)==0||c.rfind("websocket",0)==0||c=="clockMillis"||c=="platform"||
               c=="nq_host_read_bytes"||c=="nq_host_replace_bytes"){
                diagnostics.error("NQR-C8220",{},"freestanding target cannot call hosted runtime service '"+c+"'",
                    "remove hosted allocations/IO or target a hosted environment");
                return false;
            }
        }
    }
    std::unordered_map<std::string,std::string> symbols;
    std::unordered_map<std::string,const NirFunction*> fnMap;
    for(std::size_t i=0;i<program.functions.size();++i){
        const auto& fn=program.functions[i];
        fnMap[fn.name]=&fn;
        if(fn.isExtern&&!nativeExternalSupported(fn.name)&&fn.abiName!="C"&&calledFunctions.count(fn.name)){
            diagnostics.error("NQR-C8201",{},"portable C backend has no native ABI provider for external Noqeri function '"+fn.name+"'");
            return false;
        }
        if(fn.isExtern){
            const auto* provider=nativeAbiProvider(fn.name);
            std::string mismatch;
            if(provider&&!nativeAbiSignatureMatches(fn,*provider,mismatch)){
                diagnostics.error("NQR-C8212",{},"native ABI signature mismatch for '"+fn.name+"': "+mismatch,
                    "make the Noqeri extern declaration exactly match the registered SDK C ABI");
                return false;
            }
        }
        const bool isTypedCExport=(fn.isExport&&fn.abiName=="C"&&!fn.isExtern);
        const std::string symbol=(fn.isExtern||(fn.isExport&&!isTypedCExport))?fn.name:("nq_fn_"+std::to_string(i));
        if(!symbols.emplace(fn.name,symbol).second){
            diagnostics.error("NQR-C8207",{},"duplicate function symbol in portable native output");return false;
        }
    }
    bool needsNetRuntime=false;
    bool needsListRuntime=false;
    bool needsClock=false;
    bool needsMath=false;
    bool needsHostIo=false;
    auto scanRuntimeNeeds=[&](const NirFunction& f){
        for(const auto& ins:f.code){
            if(ins.op==NirOp::Call||ins.op==NirOp::EffectCall){
                if(ins.text.rfind("http",0)==0||ins.text.rfind("websocket",0)==0)needsNetRuntime=true;
                if(isListRuntimeCall(ins.text))needsListRuntime=true;
                if(ins.text=="clockMillis")needsClock=true;
                if(ins.text.rfind("file",0)==0||ins.text.rfind("fs",0)==0||ins.text.rfind("thread",0)==0||
                   ins.text=="stringToBytes"||ins.text=="bytesToString"||ins.text=="noeHostSha256")
                    needsHostIo=true;
            }
            if(ins.type.kind==TypeKind::Float||(ins.op==NirOp::Binary&&ins.text=="%"&&!ins.args.empty()&&ins.args[0]<f.registerTypes.size()&&f.registerTypes[ins.args[0]].kind==TypeKind::Float))
                needsMath=true;
            for(const auto r:ins.args)if(r<f.registerTypes.size()&&f.registerTypes[r].kind==TypeKind::Float)needsMath=true;
        }
    };
    scanRuntimeNeeds(program.entry);
    for(const auto& f:program.functions)scanRuntimeNeeds(f);
    std::ostringstream out;
    if(freestanding){
        out<<runtimeFreestandingPrelude<<"\n"<<runtimeFreestandingCore<<"\n";
    }else{
        out<<"#define NQ_NEED_LIST_RUNTIME "<<(needsListRuntime?1:0)<<"\n"
           <<"#define NQ_NEED_CLOCK "<<(needsClock?1:0)<<"\n"
           <<"#define NQ_NEED_MATH "<<(needsMath?1:0)<<"\n"
           <<runtimePrelude<<"\n";
        if(needsNetRuntime)out<<runtimeNetPrelude<<"\n"<<runtimeHttp<<"\n"<<runtimeWebsocket<<"\n";
        out<<runtimeCore<<"\n";
        if(needsHostIo)out<<runtimeHostIo<<"\n";
    }
    std::unordered_set<std::string> emittedIncludes;
    for(const auto& fn:program.functions){
        if(!fn.isExtern)continue;
        const auto* provider=nativeAbiProvider(fn.name);
        if(provider){
            if(provider->include&&emittedIncludes.insert(provider->include).second)
                out<<"#include \""<<provider->include<<"\"\n";
            if(!provider->definedInRuntime&&provider->declaration)
                out<<provider->declaration<<"\n";
        }else if(fn.abiName=="C"){
            out<<"extern "<<cAbiType(fn.resultType)<<" "<<fn.name<<"(";
            if(fn.params.empty())out<<"void";
            for(std::size_t i=0;i<fn.params.size();++i){
                if(i)out<<", ";
                Type pt;
                if(i<fn.paramTypes.size())pt=fn.paramTypes[i];
                out<<cAbiType(pt);
            }
            out<<");\n";
        }
    }
    for(const auto& fn:program.functions){
        if(fn.isExtern)continue;
        const bool isTypedCExport=(fn.isExport&&fn.abiName=="C");
        if(isTypedCExport||!fn.isExport)out<<"static ";
        out<<"uint64_t "<<symbols.at(fn.name)<<"(";
        if(fn.params.empty())out<<"void";
        for(std::size_t i=0;i<fn.params.size();++i){
            if(i)out<<", ";
            out<<"uint64_t";
        }
        out<<");\n";
    }
    if(symbols.count("nq_swarm_dispatch")){
        const auto worker=symbols.find("nq_swarm_worker");
        const auto fit=std::find_if(program.functions.begin(),program.functions.end(),[](const NirFunction& f){return f.name=="nq_swarm_worker"&&!f.isExtern;});
        if(worker==symbols.end()||fit==program.functions.end()||fit->params.size()!=3||
            fit->paramTypes.size()!=3||fit->paramTypes[0].kind!=TypeKind::Usize||
            fit->paramTypes[1].kind!=TypeKind::Usize||fit->paramTypes[2].kind!=TypeKind::Pointer||
            fit->resultType.kind!=TypeKind::Void){
            diagnostics.error("NQR-C8212",{},"Swarm dispatch requires function nq_swarm_worker(begin: usize,end: usize,context: *u8): void");
            return false;
        }
        out<<"static void nq_swarm_callback(size_t b,size_t e,void* c){(void)"<<worker->second
           <<"(b,e,(uint64_t)(uintptr_t)c);}\n"
           <<"int64_t nq_swarm_dispatch(uint64_t b,uint64_t e,uint64_t g,void* c){"
           <<"if(b>SIZE_MAX||e>SIZE_MAX||g>SIZE_MAX||!c)return -1;"
           <<"return nq_compute_parallel_for((size_t)b,(size_t)e,(size_t)g,nq_swarm_callback,c);}\n";
    }
    if(symbols.count("nq_host_read_bytes")){
        out<<R"C(
int64_t nq_host_read_bytes(uint64_t path,void* data,uint64_t capacity){
    if(!path||!data||capacity>SIZE_MAX||capacity>INT64_MAX)return -1;
    FILE* file=fopen((const char*)(uintptr_t)path,"rb");
    if(!file)return -2;
    size_t n=fread(data,1,(size_t)capacity,file);
    int ok=!ferror(file);
    if(ok && n==(size_t)capacity){int extra=fgetc(file);if(extra!=EOF||ferror(file))ok=0;}
    if(fclose(file)!=0)ok=0;
    return ok?(int64_t)n:-3;
}
)C";
    }
    if(symbols.count("nq_host_replace_bytes")){
        out<<R"C(
int64_t nq_host_replace_bytes(uint64_t path,uint64_t temp,const void* data,uint64_t length){
    if(!path||!temp||!data||length>SIZE_MAX||length>INT64_MAX)return -1;
    const char* target=(const char*)(uintptr_t)path;
    const char* staging=(const char*)(uintptr_t)temp;
    if(strcmp(target,staging)==0)return -1;
    FILE* file=fopen(staging,"wbx");
    if(!file)return -2;
    int ok=fwrite(data,1,(size_t)length,file)==(size_t)length;
    if(fflush(file)!=0)ok=0;
    if(fclose(file)!=0)ok=0;
    if(!ok){remove(staging);return -3;}
    if(rename(staging,target)!=0){remove(staging);return -4;}
    return (int64_t)length;
}
)C";
    }
    out<<"static uint64_t nq_entry(void);\n";
    for(const auto& fn:program.functions){
        if(fn.isExtern)continue;
        const bool isTypedCExport=(fn.isExport&&fn.abiName=="C");
        if(!emitFunction(out,fn,symbols,fnMap,diagnostics,symbols.at(fn.name),isTypedCExport,allowStringEquality))return false;
        if(isTypedCExport){
            if(!fn.sectionName.empty()){
                out<<"#if defined(__GNUC__) || defined(__clang__)\n__attribute__((section("<<quote(fn.sectionName)<<")))\n#endif\n";
            }
            out<<cAbiType(fn.resultType)<<" "<<fn.name<<"(";
            if(fn.params.empty())out<<"void";
            for(std::size_t i=0;i<fn.params.size();++i){
                if(i)out<<", ";
                Type pt;
                if(i<fn.paramTypes.size())pt=fn.paramTypes[i];
                out<<cAbiType(pt)<<" p"<<i;
            }
            out<<"){\n";
            std::ostringstream callExpr;
            callExpr<<symbols.at(fn.name)<<"(";
            for(std::size_t i=0;i<fn.params.size();++i){
                if(i)callExpr<<", ";
                Type pt;
                if(i<fn.paramTypes.size())pt=fn.paramTypes[i];
                callExpr<<cAbiToU64(pt,"p"+std::to_string(i));
            }
            callExpr<<")";
            if(fn.resultType.kind==TypeKind::Void)out<<" (void)"<<callExpr.str()<<";\n}\n";
            else out<<" return "<<cAbiFromU64(fn.resultType,callExpr.str())<<";\n}\n";
        }
    }
    if(!emitFunction(out,program.entry,symbols,fnMap,diagnostics,"nq_entry",false,allowStringEquality))return false;
    out<<"typedef struct nq_abi_view { uint32_t v; uint32_t s; void* ctx; int32_t (*w)(void*,const char*,size_t); } nq_abi_view;\n"
       <<"int64_t noqeri_entry(void* abi_ptr){\n"
       <<"    if(abi_ptr){\n"
       <<"        nq_abi_view* a = (nq_abi_view*)abi_ptr;\n"
       <<"        nq_abi_ctx=a->ctx;\n"
       <<"        nq_abi_write=a->w;\n"
       <<"    }\n"
       <<"    return (int64_t)nq_entry();\n"
       <<"}\n"
       <<"#if !defined(NOQERI_NO_MAIN) && !defined(NOQERI_FREESTANDING)\n"
       <<"int main(void){return (int)noqeri_entry(NULL);}\n"
       <<"#elif defined(NOQERI_FREESTANDING) && !defined(NOQERI_NO_MAIN) && defined(__linux__) && defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))\n"
       <<"__attribute__((naked, noreturn)) void _start(void){\n"
       <<"    __asm__ __volatile__(\n"
       <<"        \"xor %%ebp, %%ebp\\n\"\n"
       <<"        \"xor %%edi, %%edi\\n\"\n"
       <<"        \"and $-16, %%rsp\\n\"\n"
       <<"        \"call noqeri_entry\\n\"\n"
       <<"        \"mov %%eax, %%edi\\n\"\n"
       <<"        \"mov $231, %%eax\\n\"\n"
       <<"        \"syscall\\n\"\n"
       <<"        ::: \"memory\");\n"
       <<"}\n"
       <<"#elif defined(NOQERI_FREESTANDING) && !defined(NOQERI_NO_MAIN) && defined(__linux__) && defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))\n"
       <<"__attribute__((naked, noreturn)) void _start(void){\n"
       <<"    __asm__ __volatile__(\n"
       <<"        \"mov x29, #0\\n\"\n"
       <<"        \"mov x0, #0\\n\"\n"
       <<"        \"bl noqeri_entry\\n\"\n"
       <<"        \"mov x8, #94\\n\"\n"
       <<"        \"svc #0\\n\"\n"
       <<"        ::: \"memory\");\n"
       <<"}\n"
       <<"#elif defined(NOQERI_FREESTANDING) && !defined(NOQERI_NO_MAIN) && defined(__linux__) && defined(__riscv) && (__riscv_xlen == 64) && (defined(__GNUC__) || defined(__clang__))\n"
       <<"__attribute__((naked, noreturn)) void _start(void){\n"
       <<"    __asm__ __volatile__(\n"
       <<"        \"li a0, 0\\n\"\n"
       <<"        \"call noqeri_entry\\n\"\n"
       <<"        \"li a7, 94\\n\"\n"
       <<"        \"ecall\\n\"\n"
       <<"        ::: \"memory\");\n"
       <<"}\n"
       <<"#endif\n";
    auto parent=output.parent_path();if(parent.empty())parent=".";
    std::error_code ec;std::filesystem::create_directories(parent,ec);
    if(ec){diagnostics.error("NQR-C8208",{},"cannot create portable C output directory: "+ec.message());return false;}
    std::ofstream file(output,std::ios::binary|std::ios::trunc);
    if(!file){diagnostics.error("NQR-C8208",{},"could not open portable C output file");return false;}
    file<<out.str();
    if(!file.good()){diagnostics.error("NQR-C8208",{},"failed to write portable C source");return false;}
    return true;
}
} // namespace noe
