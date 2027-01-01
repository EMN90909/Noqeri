// Narrow POSIX capability for atomic replacement of a single snapshot in an
// owner-controlled directory. Schema and authentication policy remain in Noqeri.
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define NQ_LSE_MAX_BYTES (16777216u + 80u)
static const char *const state_name = "state.nqlse";
static const char *const lock_name = "state.lock";

static int regular_owned(int fd) {
    struct stat st;
    return fstat(fd,&st)==0 && S_ISREG(st.st_mode) && st.st_uid==geteuid() &&
           st.st_nlink==1 && !(st.st_mode & 0022);
}
static int write_all(int fd,const uint8_t *p,size_t n) {
    while(n) {
        ssize_t r=write(fd,p,n);
        if(r<0 && errno==EINTR) continue;
        if(r<=0) return -1;
        p+=(size_t)r; n-=(size_t)r;
    }
    return 0;
}
static int sync_fd(int fd) {
    int rc;
    do { rc=fsync(fd); } while(rc<0 && errno==EINTR);
    return rc;
}
static int matches(int dirfd,const uint8_t *expected,size_t n) {
    int fd=openat(dirfd,state_name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(fd<0) return errno==ENOENT ? (n==0 ? 1 : 0) : -1;
    if(!regular_owned(fd)) {close(fd); return -1;}
    struct stat st;
    if(fstat(fd,&st)<0) {close(fd); return -1;}
    if(n==0 || st.st_size<0 || (uintmax_t)st.st_size!=n) {close(fd); return 0;}
    uint8_t bytes[4096];
    size_t pos=0;
    while(pos<n) {
        size_t remaining=n-pos; if(remaining>sizeof(bytes)) remaining=sizeof(bytes);
        ssize_t r=read(fd,bytes,remaining);
        if(r<0 && errno==EINTR) continue;
        if(r<=0) {close(fd); return -1;}
        if(memcmp(bytes,expected+pos,(size_t)r)!=0) {close(fd);return 0;}
        pos+=(size_t)r;
    }
    uint8_t extra;
    ssize_t r;
    do {r=read(fd,&extra,1);} while(r<0 && errno==EINTR);
    close(fd);
    return r==0 ? 1 : (r>0 ? 0 : -1);
}

// Status: 0 durable commit; 1 conflict; 2 renamed but directory fsync failed
// (commit uncertain, reload); negative means old state remains untouched.
int64_t nq_lse_compare_replace(int64_t dirfd_arg,const uint8_t *expected,size_t expected_len,
                               const uint8_t *next,size_t next_len) {
    if(dirfd_arg<0 || (uint64_t)dirfd_arg>2147483647u || expected_len>NQ_LSE_MAX_BYTES ||
       next_len<80u || next_len>NQ_LSE_MAX_BYTES || !next || (expected_len && !expected)) return -1;
    int dirfd=(int)dirfd_arg;
    struct stat dir;
    if(fstat(dirfd,&dir)<0 || !S_ISDIR(dir.st_mode) || dir.st_uid!=geteuid() || (dir.st_mode&0022)) return -1;
    int lock=openat(dirfd,lock_name,O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK,0600);
    if(lock<0) return -1;
    if(!regular_owned(lock)) {close(lock);return -1;}
    int rc=-1;
    for(unsigned attempt=0;attempt<100;attempt++) {
        rc=flock(lock,LOCK_EX|LOCK_NB);
        if(rc==0) break;
        if(errno!=EWOULDBLOCK && errno!=EAGAIN && errno!=EINTR) break;
        const struct timespec delay={0,10000000L};
        nanosleep(&delay,NULL);
    }
    if(rc<0) {close(lock);return -1;}
    int64_t result=-1;
    int fd=-1;
    int created=0;
    char temp[96]={0};
    int match=matches(dirfd,expected,expected_len);
    if(match<=0) {result=match==0?1:-1;goto cleanup;}
    // A crash may leave a temporary file; bounded O_EXCL candidates prevent
    // clobbering it or any other process's staging file.
    for(unsigned attempt=0;attempt<128;attempt++) {
        int n=snprintf(temp,sizeof(temp),".state.%ld.%u.tmp",(long)getpid(),attempt);
        if(n<=0 || (size_t)n>=sizeof(temp)) goto cleanup;
        fd=openat(dirfd,temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
        if(fd>=0) {created=1;break;}
        if(errno!=EEXIST) goto cleanup;
    }
    if(fd<0) goto cleanup;
    if(write_all(fd,next,next_len)<0 || sync_fd(fd)<0) goto cleanup;
#ifdef NQ_LSE_TEST_CRASH_BEFORE_RENAME
    _exit(77);
#endif
#ifdef NQ_LSE_TEST_FAIL_BEFORE_RENAME
    // Test-only injection; not compiled into production binaries.
    goto cleanup;
#endif
    if(close(fd)<0) {fd=-1; goto cleanup;}
    fd=-1;
    if(renameat(dirfd,temp,dirfd,state_name)<0) goto cleanup;
    temp[0]=0;
#ifdef NQ_LSE_TEST_UNCERTAIN_AFTER_RENAME
    result=2;
#else
    result=sync_fd(dirfd)==0?0:2;
#endif
cleanup:
    if(fd>=0) close(fd);
    // Only unlink a staging name we actually created, not an O_EXCL collision.
    if(temp[0] && created) unlinkat(dirfd,temp,0);
    close(lock);
    return result;
}
