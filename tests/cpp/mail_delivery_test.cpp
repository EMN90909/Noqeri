#include "noqeri/mail_delivery.h"
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <atomic>
#include <unistd.h>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::abort(); } } while(0)
int main() {
    CHECK(nq_mail_retry_delay(100,1000,0)==100);
    CHECK(nq_mail_retry_delay(100,1000,3)==800);
    CHECK(nq_mail_retry_delay(100,1000,UINT32_MAX)==1000);
    CHECK(nq_mail_retry_delay(UINT64_MAX-1,UINT64_MAX,1)==UINT64_MAX);
    CHECK(nq_mail_retry_delay(0,100,1)==0);
    EVP_PKEY_CTX* ctx=EVP_PKEY_CTX_new_id(EVP_PKEY_RSA,nullptr);
    EVP_PKEY* key=nullptr;
    CHECK(ctx && EVP_PKEY_keygen_init(ctx)>0 &&
          EVP_PKEY_CTX_set_rsa_keygen_bits(ctx,2048)>0 && EVP_PKEY_keygen(ctx,&key)>0);
    BIO* priv=BIO_new(BIO_s_mem()); BIO* pub=BIO_new(BIO_s_mem());
    CHECK(priv && pub && PEM_write_bio_PrivateKey(priv,key,nullptr,nullptr,0,nullptr,nullptr)==1 &&
          PEM_write_bio_PUBKEY(pub,key)==1);
    char* pr=nullptr; char* pu=nullptr;
    long pn=BIO_get_mem_data(priv,&pr), un=BIO_get_mem_data(pub,&pu);
    CHECK(pn>0 && un>0);
    uint8_t msg[]={0,1,2,3},sig[256]{};
    CHECK(nq_mail_rsa_sha256_sign(reinterpret_cast<uint8_t*>(pr),pn,msg,sizeof msg,sig,1)<0);
    CHECK(nq_mail_rsa_sha256_sign(reinterpret_cast<uint8_t*>(pr),pn,msg,sizeof msg,sig,sizeof sig)==256);
    CHECK(nq_mail_rsa_sha256_verify(reinterpret_cast<uint8_t*>(pu),un,msg,sizeof msg,sig,sizeof sig)==1);
    msg[0]=4;
    CHECK(nq_mail_rsa_sha256_verify(reinterpret_cast<uint8_t*>(pu),un,msg,sizeof msg,sig,sizeof sig)==0);
    BIO_free(priv); BIO_free(pub); EVP_PKEY_free(key); EVP_PKEY_CTX_free(ctx);
    char dir[]="/tmp/nq-mail-test-XXXXXX"; CHECK(mkdtemp(dir));
    std::string path=std::string(dir)+"/queue.db";
    auto* q=nq_mail_queue_open(path.c_str()); CHECK(q);
    auto* q2=nq_mail_queue_open(path.c_str()); CHECK(q2);
    CHECK(nq_mail_queue_enqueue(q,"a",msg,sizeof msg,10)==0);
    CHECK(nq_mail_queue_enqueue(q2,"a",msg,sizeof msg,10)<0);
    char id[129]{}; CHECK(nq_mail_queue_claim(q,"early",9,id,sizeof id)==0);
    std::atomic<int> wins{0}; std::atomic<int> winner{0};
    auto claim=[&](nq_mail_queue* db,const char* token,int index) {
        char local[129]{};
        int rc=nq_mail_queue_claim(db,token,10,local,sizeof local);
        CHECK(rc==0 || rc==1);
        if(rc==1){CHECK(std::strcmp(local,"a")==0);++wins;winner=index;}
    };
    std::thread a(claim,q,"one",1), b(claim,q2,"two",2); a.join();b.join();
    CHECK(wins==1);
    const char* token=winner==1?"one":"two";
    uint8_t out[4]{};
    CHECK(nq_mail_queue_read(q,"a",token,out,sizeof out)==4 && std::memcmp(out,msg,4)==0);
    CHECK(nq_mail_queue_finish(q,"a","wrong",0,0)<0);
    CHECK(nq_mail_queue_finish(q,"a",token,1,20)==0);
    CHECK(nq_mail_queue_claim(q,"three",19,id,sizeof id)==0);
    CHECK(nq_mail_queue_claim(q,"three",20,id,sizeof id)==1);
    nq_mail_queue_close(q2);nq_mail_queue_close(q);
    q=nq_mail_queue_open(path.c_str()); CHECK(q);
    CHECK(nq_mail_queue_recover(q)==0);
    CHECK(nq_mail_queue_claim(q,"four",100,id,sizeof id)==0);
    CHECK(nq_mail_queue_enqueue(q,"a",msg,sizeof msg,0)<0);
    CHECK(nq_mail_queue_enqueue(q,"b",msg,sizeof msg,0)==0);
    CHECK(nq_mail_queue_claim(q,"five",100,id,sizeof id)==1);
    CHECK(nq_mail_queue_finish(q,"b","five",0,0)==0);
    CHECK(nq_mail_queue_claim(q,"six",100,id,sizeof id)==0);
    nq_mail_queue_close(q);
    std::remove(path.c_str());std::remove((path+"-wal").c_str());std::remove((path+"-shm").c_str());rmdir(dir);
    return 0;
}
