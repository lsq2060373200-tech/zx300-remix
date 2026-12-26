/* SPDX-License-Identifier: MIT. Shared cross-process display ownership; no pointers. */
#ifndef ZX_DISPLAY_LEASE_H
#define ZX_DISPLAY_LEASE_H
#include <stdint.h>
#include <stdbool.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>
#define ZX_DISPLAY_PATH "/tmp/zx300-display"
#define ZX_DISPLAY_MAGIC 0x5a584433u
struct zx_display_lease {
 volatile uint32_t magic,sequence,deadline_low,deadline_high,generation;
 volatile uint32_t acknowledged,redirect_errors,presented,offscreen;
};
static inline uint64_t zx_display_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static inline bool zx_display_read(struct zx_display_lease*l,uint64_t*deadline){
 if(!l||l->magic!=ZX_DISPLAY_MAGIC)return false;
 for(int attempt=0;attempt<3;attempt++){
  uint32_t s=l->sequence;if(s&1)continue;__sync_synchronize();
  uint64_t end=((uint64_t)l->deadline_high<<32)|l->deadline_low;
  __sync_synchronize();if(s==l->sequence){*deadline=end;return true;}
 }
 return false;
}
static inline bool zx_display_active_at(struct zx_display_lease*l,uint64_t now){
 uint64_t end=0;return zx_display_read(l,&end)&&end>now&&end-now<=4000;
}
static inline void zx_display_set(struct zx_display_lease*l,uint64_t deadline){
 l->sequence++;__sync_synchronize();l->deadline_low=(uint32_t)deadline;l->deadline_high=(uint32_t)(deadline>>32);__sync_synchronize();l->sequence++;
}
static inline struct zx_display_lease*zx_display_map(bool create){
 int fd=open(ZX_DISPLAY_PATH,O_RDWR|O_CLOEXEC|O_NOFOLLOW|(create?O_CREAT:0),0660);if(fd<0)return NULL;
 if(create&&(fchown(fd,0,100)||fchmod(fd,0660))){close(fd);return NULL;}
 struct stat st;if(fstat(fd,&st)||st.st_uid!=0||st.st_gid!=100||(st.st_mode&007)||!S_ISREG(st.st_mode)){close(fd);return NULL;}
 if(create&&ftruncate(fd,4096)){close(fd);return NULL;}
 if(!create&&st.st_size!=4096){close(fd);return NULL;}
 void*p=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);close(fd);return p==MAP_FAILED?NULL:p;
}
#endif
