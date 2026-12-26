/* SPDX-License-Identifier: MIT
 * Private persistent entropy seed and RTC lifecycle for Sony Linux 3.10.
 * No network time or certificate verification bypass.
 */
#define _GNU_SOURCE
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/ioctl.h>
#include <sys/file.h>
#include <errno.h>
#include <linux/rtc.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define STATE "/data/rockbox-zx300/network"
#define RUN "/tmp/zx300-pan-r22"
#include "pan/network_time.h"
static void wipe(void *data,size_t size){volatile unsigned char *p=data;while(size--)*p++=0;}
static int all(int fd,void *buf,size_t size,int writing) {
    unsigned char *p=buf;
    while(size) { ssize_t n=writing?write(fd,p,size):read(fd,p,size);if(n<0&&errno==EINTR)continue;if(n<=0)return -1;p+=n;size-=n; }return 0;
}
static int atomic_save(const char *name,void *data,size_t size) {
    char path[256],tmp[256];snprintf(path,sizeof(path),STATE "/%s",name);snprintf(tmp,sizeof(tmp),STATE "/%s.new",name);
    int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);if(fd<0)return -1;
    int r=all(fd,data,size,1);if(fsync(fd))r=-1;if(close(fd))r=-1;
    if(r||rename(tmp,path))return -1;
    fd=open(STATE,O_RDONLY|O_DIRECTORY);if(fd<0)return -1;r=fsync(fd);close(fd);return r;
}
static int clock_checkpoint(void) {
    time_t now=time(NULL);if(!network_clock_ready(now))return -1;
    char buf[32];int len=snprintf(buf,sizeof(buf),"%lld\n",(long long)now);
    if(atomic_save("last-time",buf,len))return -1;
    int fd=open("/dev/rtc0",O_RDWR);if(fd<0)return -1;
    struct tm t;gmtime_r(&now,&t);
    struct rtc_time rt={.tm_sec=t.tm_sec,.tm_min=t.tm_min,.tm_hour=t.tm_hour,.tm_mday=t.tm_mday,
       .tm_mon=t.tm_mon,.tm_year=t.tm_year,.tm_wday=t.tm_wday,.tm_yday=t.tm_yday,.tm_isdst=0};
    int r=ioctl(fd,RTC_SET_TIME,&rt);close(fd);return r;
}
static int seed_once(void) {
    struct stat st;
    if(!lstat(RUN "/entropy-ready",&st))
        return S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&!(st.st_mode&077)?0:-1;
    unsigned char seed[64]={0},next[64]={0};
    int result=-1,fd=open(STATE "/random-seed",O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0||fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||
       st.st_size!=64||(st.st_mode&077)||all(fd,seed,sizeof(seed),0))goto done;
    close(fd);
    fd=open("/dev/urandom",O_RDWR);
    if(fd<0||all(fd,seed,sizeof(seed),1)||all(fd,next,sizeof(next),0))goto done;
    if(atomic_save("random-seed",next,sizeof(next)))goto done;
    close(fd);
    fd=open(RUN "/entropy-ready",O_CREAT|O_EXCL|O_NOFOLLOW|O_WRONLY,0600);
    if(fd>=0)result=0;
done:
    if(fd>=0)close(fd);
    wipe(seed,sizeof(seed));wipe(next,sizeof(next));
    return result;
}
static time_t read_epoch(const char *path) {
    char buf[32]={0};
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return 0;
    ssize_t n=read(fd,buf,sizeof(buf)-1);close(fd);
    return (n==10||n==11)&&!memchr(buf,0,(size_t)n)?network_parse_epoch(buf):0;
}
static time_t read_rtc(void) {
    int fd=open("/dev/rtc0",O_RDONLY);
    if(fd>=0){
        struct rtc_time rt;
        int result=ioctl(fd,RTC_RD_TIME,&rt);close(fd);
        if(!result){
            struct tm t={.tm_sec=rt.tm_sec,.tm_min=rt.tm_min,.tm_hour=rt.tm_hour,
                .tm_mday=rt.tm_mday,.tm_mon=rt.tm_mon,.tm_year=rt.tm_year};
            time_t stamp=timegm(&t);
            if(network_clock_ready(stamp))return stamp;
        }
    }
    /* The framework may already hold the exclusive RTC character device. */
    return read_epoch("/sys/class/rtc/rtc0/since_epoch");
}
static int initialize(void) {
    if(seed_once()){fputs("seed_init_failed\n",stderr);return 3;}
    time_t now=time(NULL);
    if(network_clock_ready(now)&&!access(RUN "/clock-ready",F_OK))return 0;
    if(!network_clock_ready(now)){
        time_t best=network_clock_candidate(now,read_rtc(),read_epoch(STATE "/last-time"));
        if(!best){fputs("clock_unavailable\n",stderr);return 4;}
        struct timeval tv={best,0};
        if(settimeofday(&tv,NULL)||!network_clock_ready(time(NULL))){
            fputs("clock_set_failed\n",stderr);return 4;
        }
    }
    /* A usable system clock is sufficient for TLS. Hardware persistence
     * can be unavailable while Sony holds rtc0. Retry on disconnect. */
    if(clock_checkpoint())fputs("rtc_checkpoint_deferred\n",stderr);
    int fd=open(RUN "/clock-ready",O_WRONLY|O_CREAT|O_NOFOLLOW,0600);
    if(fd>=0)close(fd);
    return 0;
}
int main(int argc,char **argv) {
    if(argc!=2)return 2;
    umask(077);mkdir(STATE,0700);mkdir(RUN,0700);
    /* The worker, radio controller and disconnect hook share .new files. */
    int lock=open(STATE,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(lock<0||flock(lock,LOCK_EX)){fputs("seed_init_failed\n",stderr);return 3;}
    int result=2;
    if(!strcmp(argv[1],"checkpoint")){
        result=clock_checkpoint()?1:0;
        printf("rtc_checkpoint=%s\n",result?"failed":"ok");
    }else if(!strcmp(argv[1],"init")){
        result=initialize();
        if(!result)puts("state_ready");
    }
    close(lock);
    return result;
}
