// Narrow Linux file capability; all format, identity and MAC policy in Noqeri.
// A private pre-opened directory is the only authority; a run is immutable.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <linux/fs.h>
#define REV_MIN 124u
#define REV_MAX 16777328u
static const char name[] = "trace.nqrev";
static int private_dir(int64_t d) {
    struct stat s;
    return d>=0 && d<=2147483647 && fstat((int)d,&s)==0 && S_ISDIR(s.st_mode) &&
        s.st_uid==geteuid() && !(s.st_mode&0077);
}
static int private_file(int fd,struct stat *s) {
    return fstat(fd,s)==0 && S_ISREG(s->st_mode) && s->st_uid==geteuid() &&
        s->st_nlink==1 && !(s->st_mode&0077);
}
static int sync_fd(int fd) {
    int r; do { r=fsync(fd); } while(r<0 && errno==EINTR); return r;
}
int64_t nq_rev_file_publish(int64_t dirarg,const uint8_t *data,size_t size) {
    if(!private_dir(dirarg) || !data || size<REV_MIN || size>REV_MAX) return -1;
    int d=(int)dirarg,fd=-1;
    char temp[96];
    for(unsigned i=0;i<128;i++) {
        int n=snprintf(temp,sizeof(temp),".rev.%ld.%u.tmp",(long)getpid(),i);
        if(n<=0 || (size_t)n>=sizeof(temp)) return -1;
        fd=openat(d,temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
        if(fd>=0) break;
        if(errno!=EEXIST) return -1;
    }
    if(fd<0) return -1;
    int64_t result=-1;
    size_t pos=0;
    while(pos<size) {
        ssize_t n=write(fd,data+pos,size-pos);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) goto done;
        pos+=(size_t)n;
    }
    if(sync_fd(fd)<0) goto done;
#ifdef NQ_REV_TEST_CRASH_BEFORE_RENAME
    _exit(77);
#endif
#ifdef NQ_REV_TEST_FAIL_BEFORE_RENAME
    goto done;
#endif
    if(close(fd)<0) {fd=-1;goto done;}
    fd=-1;
    // Linux atomic no-replace; unsupported syscall/filesystem fails closed.
    if(syscall(SYS_renameat2,d,temp,d,name,RENAME_NOREPLACE)<0) {
        if(errno==EEXIST) result=1;
        goto done;
    }
    temp[0]=0;
#ifdef NQ_REV_TEST_UNCERTAIN_AFTER_RENAME
    result=2;
#else
    result=sync_fd(d)==0?0:2;
#endif
done:
    if(fd>=0) close(fd);
    if(temp[0]) unlinkat(d,temp,0);
    return result;
}
int64_t nq_rev_file_read(int64_t dirarg,uint8_t *data,size_t capacity) {
    if(!private_dir(dirarg) || !data || capacity<REV_MIN || capacity>REV_MAX) return -1;
    int fd=openat((int)dirarg,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(fd<0) return -1;
    struct stat s;
    int64_t result=-1;
    if(!private_file(fd,&s) || s.st_size<REV_MIN || (uintmax_t)s.st_size>capacity) goto done;
    size_t size=(size_t)s.st_size,pos=0;
    while(pos<size) {
        ssize_t n=read(fd,data+pos,size-pos);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) goto done;
        pos+=(size_t)n;
    }
    uint8_t extra;
    ssize_t n;
    do {n=read(fd,&extra,1);} while(n<0 && errno==EINTR);
    if(n==0) result=(int64_t)size;
done:
    close(fd);
    return result;
}
