/* R25.7: Rust PCM transport, async AI, 4x hardware output; original mixer/power guard. */
#ifndef ZX_R257_CLOUD_AI_H
#define ZX_R257_CLOUD_AI_H
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <math.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/file.h>
#include <poll.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#ifndef CA_WORKER
#define CA_WORKER "/system/vendor/unknown321/dsee-r20/r20-worker"
#define CA_DIR "/contents/zx300-dsee-cloud/r257"
#define CA_DMP_SAVED CA_DIR "/dmp_session_saved"
#define CA_FLAG "/contents/zx300-dsee-cloud/r257/enabled"
#define CA_FX_DN CA_DIR "/dn"
#define CA_FX_EQ CA_DIR "/eq"
#define CA_FX_VPT CA_DIR "/vpt"
#define CA_FX_DC CA_DIR "/dc"
#define CA_FX_VINYL CA_DIR "/vinyl"
#define CA_FX_VPTMODE CA_DIR "/vpt_mode"
#define CA_FX_DCTYPE CA_DIR "/dc_type"
#define CA_FX_VINYLTYPE CA_DIR "/vinyl_type"
#define CA_FX_DSEEMODE CA_DIR "/dsee_mode"
#define CA_FX_EQBANDS CA_DIR "/eq_bands"
#endif
#ifndef CA_SHADOW
#define CA_SHADOW "/contents/zx300-dsee-cloud/r257/shadow"
#endif
#define CA_MAGIC 0x52323031u
#define CA_N 512u
#define CA_DRY (320u*CA_N)
#define CA_QUAL 4096u
#define CA_STATE CA_DIR "/state"
struct ca_request {uint32_t magic,seq,op;unsigned char track[100],output[100],format[20];float pcm[1024];};
struct ca_response {uint32_t magic,seq,op;int32_t result;uint32_t delay;unsigned char format[20];float pcm[4096];};
_Static_assert(sizeof(struct ca_request)==4328,"request ABI");
_Static_assert(sizeof(struct ca_response)==16424,"response ABI");
/* Rust owns the input and tagged output rings; C retains ALSA and IPC. */
extern void r257_reset(void);
extern unsigned r257_pending(void);
extern size_t r257_ring_bytes(void);
extern int r257_push(const float *src),r257_pop(float *dst);
extern void r257_wet_put(uint64_t tag,const float *src);
extern int r257_wet_get(uint64_t tag,float *dst);
extern int r257_render(const int32_t *dry,const float *wet,int32_t *dst,uint64_t emitted,uint64_t accepted,unsigned n,int have,float *mix,float *delta,float pad);
static struct {
 pthread_t thread;pthread_mutex_t lock;atomic_int stop,fault,qualified,ready;atomic_uint wet_count,dry_count;
 int started,fd,pid,live,failures,lockfd,checkpoint;unsigned fs,bytes,id,lead,fill;
 uint64_t accepted,emitted;
 float assemble[CA_N*2];
 int32_t dry[CA_DRY*2];float wet_mix,last_delta[2];
} ca;
static int ca_abandoned;
/* Volatile UI telemetry; never write PCM or account data. Only playback thread publishes. */
static unsigned ca_hw_rate,ca_hw_bits,ca_source_rate,ca_source_bits,ca_source_kbps;
static unsigned ca_last_mode;static uint64_t ca_status_at;
/* Local telemetry transport only. Bounded, nonblocking; no new thread or service. */
#include <netinet/in.h>
#ifndef CA_HTTP_PORT
#define CA_HTTP_PORT 18756
#endif
static int ca_http_listener=-1,ca_http_client=-1;
static uint64_t ca_http_retry,ca_http_since;
static char ca_http_json[768],ca_http_request[2048];
static unsigned ca_http_used;
static void ca_http_drop(void){if(ca_http_client>=0)close(ca_http_client);ca_http_client=-1;ca_http_used=0;}
static void ca_flag_set(const char *path,int on){
 if(on){int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);if(fd>=0)close(fd);}else unlink(path);
}
static int ca_type_get(const char *path,int def){
 FILE *f=fopen(path,"r");if(!f)return def;int v=def;if(fscanf(f,"%d",&v)!=1)v=def;fclose(f);return v;
}
static void ca_type_set(const char *path,int value){
 FILE *f=fopen(path,"w");if(f){fprintf(f,"%d\n",value);fclose(f);}
}
static void ca_eq_get(int *bands){
 for(int i=0;i<10;i++)bands[i]=0;
 FILE *f=fopen(CA_FX_EQBANDS,"r");if(!f)return;
 for(int i=0;i<10;i++){int v=0;if(fscanf(f,"%d",&v)!=1)break;if(v<-10)v=-10;if(v>10)v=10;bands[i]=v;}
 fclose(f);
}
static void ca_eq_set(const int *bands){
 FILE *f=fopen(CA_FX_EQBANDS,"w");if(!f)return;
 for(int i=0;i<10;i++)fprintf(f,"%d ",bands[i]);
 fprintf(f,"\n");fclose(f);
}
static void ca_http_tick(uint64_t now){
 if(ca_http_listener<0){
  if(now<ca_http_retry)return;ca_http_retry=now+5000;
  int fd=socket(AF_INET,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);if(fd<0)return;
  int yes=1;(void)setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof yes);
  struct sockaddr_in a={0};a.sin_family=AF_INET;a.sin_port=htons(CA_HTTP_PORT);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
  if(bind(fd,(struct sockaddr*)&a,sizeof a)||listen(fd,2)){close(fd);return;}ca_http_listener=fd;
 }
 if(ca_http_client>=0&&(now<ca_http_since||now-ca_http_since>400))ca_http_drop();
 if(ca_http_client<0){int fd=accept4(ca_http_listener,NULL,NULL,SOCK_NONBLOCK|SOCK_CLOEXEC);if(fd<0)return;ca_http_client=fd;ca_http_since=now;}
 ssize_t n=recv(ca_http_client,ca_http_request+ca_http_used,sizeof ca_http_request-1-ca_http_used,MSG_DONTWAIT);
 if(n<=0){if(n==0||(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR))ca_http_drop();return;}
 ca_http_used+=(unsigned)n;ca_http_request[ca_http_used]=0;
 if(!strstr(ca_http_request,"\r\n\r\n")){if(ca_http_used==sizeof ca_http_request-1)ca_http_drop();return;}
 /* Local DSEE switch. The value is read by ca_begin on the next playback. */
 if(!strncmp(ca_http_request,"GET /r256-dsee",14)){
  char *p=strstr(ca_http_request,"on=");if(p){
   if(p[3]=='1'){int fd=open(CA_FLAG,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);if(fd>=0)close(fd);}
   else unlink(CA_FLAG);
  }
  int en=access(CA_FLAG,F_OK)==0;char body[32];int m=snprintf(body,sizeof body,"{\"enabled\":%d}\n",en);
  char reply[256];int len=snprintf(reply,sizeof reply,"HTTP/1.0 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: %d\r\n\r\n%s",m,body);
  if(len>0&&len<(int)sizeof reply)(void)send(ca_http_client,reply,(size_t)len,MSG_DONTWAIT|MSG_NOSIGNAL);
  ca_http_drop();return;
 }
 if(!strncmp(ca_http_request,"GET /r256-eq",12)){
  int bands[10];ca_eq_get(bands);
  char *bp=strstr(ca_http_request,"band="),*vp=strstr(ca_http_request,"value=");
  if(bp&&vp){int b=atoi(bp+5),v=atoi(vp+6);if(b>=0&&b<10){if(v<-10)v=-10;if(v>10)v=10;bands[b]=v;ca_eq_set(bands);}}
  char body[160];int m=snprintf(body,sizeof body,"{\"eqBands\":[%d,%d,%d,%d,%d,%d,%d,%d,%d,%d]}\n",bands[0],bands[1],bands[2],bands[3],bands[4],bands[5],bands[6],bands[7],bands[8],bands[9]);
  char reply[256];int len=snprintf(reply,sizeof reply,"HTTP/1.0 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: %d\r\n\r\n%s",m,body);
  if(len>0&&len<(int)sizeof reply)(void)send(ca_http_client,reply,(size_t)len,MSG_DONTWAIT|MSG_NOSIGNAL);
  ca_http_drop();return;
 }
 if(!strncmp(ca_http_request,"GET /r256-type",14)){
  char *kp=strstr(ca_http_request,"kind=");char *vp=strstr(ca_http_request,"value=");
  if(kp&&vp){
   char kind[16]={0};sscanf(kp+5,"%15[^& \r\n]",kind);int v=atoi(vp+6);
   if(!strcmp(kind,"vpt")){if(v<1)v=1;if(v>4)v=4;ca_type_set(CA_FX_VPTMODE,v);}
   else if(!strcmp(kind,"dc")){if(v<1)v=1;if(v>6)v=6;ca_type_set(CA_FX_DCTYPE,v);}
   else if(!strcmp(kind,"vinyl")){if(v<1)v=1;if(v>4)v=4;ca_type_set(CA_FX_VINYLTYPE,v);}
   else if(!strcmp(kind,"dsee")){if(v<1)v=1;if(v>5)v=5;ca_type_set(CA_FX_DSEEMODE,v);}
  }
  int vpt=ca_type_get(CA_FX_VPTMODE,3),dc=ca_type_get(CA_FX_DCTYPE,2);
  int vinyl=ca_type_get(CA_FX_VINYLTYPE,2),dsee=ca_type_get(CA_FX_DSEEMODE,1);
  char body[160];int m=snprintf(body,sizeof body,"{\"vptMode\":%d,\"dcFilter\":%d,\"vinylType\":%d,\"dseeMode\":%d}\n",vpt,dc,vinyl,dsee);
  char reply[256];int len=snprintf(reply,sizeof reply,"HTTP/1.0 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: %d\r\n\r\n%s",m,body);
  if(len>0&&len<(int)sizeof reply)(void)send(ca_http_client,reply,(size_t)len,MSG_DONTWAIT|MSG_NOSIGNAL);
  ca_http_drop();return;
 }
 if(!strncmp(ca_http_request,"GET /r256-fx",12)){
  char *d=strstr(ca_http_request,"dn=");char *e=strstr(ca_http_request,"eq=");
  if(d)ca_flag_set(CA_FX_DN,d[3]=='1');
  if(e)ca_flag_set(CA_FX_EQ,e[3]=='1');
  char *v=strstr(ca_http_request,"vpt=");
  char *p=strstr(ca_http_request,"dc=");char *y=strstr(ca_http_request,"vinyl=");
  if(v)ca_flag_set(CA_FX_VPT,v[4]=='1');
   if(p)ca_flag_set(CA_FX_DC,p[3]=='1');
  if(y)ca_flag_set(CA_FX_VINYL,y[6]=='1');
  int dn=access(CA_FX_DN,F_OK)==0,eq=access(CA_FX_EQ,F_OK)==0;
  int vpt=access(CA_FX_VPT,F_OK)==0;
  int dc=access(CA_FX_DC,F_OK)==0,vinyl=access(CA_FX_VINYL,F_OK)==0;
  char body[96];int m=snprintf(body,sizeof body,"{\"dn\":%d,\"eq\":%d,\"vpt\":%d,\"dc\":%d,\"vinyl\":%d}\n",dn,eq,vpt,dc,vinyl);
  char reply[256];int len=snprintf(reply,sizeof reply,"HTTP/1.0 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: %d\r\n\r\n%s",m,body);
  if(len>0&&len<(int)sizeof reply)(void)send(ca_http_client,reply,(size_t)len,MSG_DONTWAIT|MSG_NOSIGNAL);
  ca_http_drop();return;
 }
 /* One fixed read-only route. No file/path/user input is interpreted. */
 int ok=!strncmp(ca_http_request,"GET /r256-status HTTP/1.",24)&&ca_http_json[0];
 const char *body=ok?ca_http_json:"{}\n";char response[1024];
 int len=snprintf(response,sizeof response,"HTTP/1.0 %s\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: %zu\r\n\r\n%s",ok?"200 OK":"404 Not Found",strlen(body),body);
 if(len>0&&len<(int)sizeof response)(void)send(ca_http_client,response,(size_t)len,MSG_DONTWAIT|MSG_NOSIGNAL);
 ca_http_drop();
}

static void ca_publish(unsigned mode,int force){
 struct timespec t;if(clock_gettime(CLOCK_REALTIME,&t))return;
 uint64_t now=(uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;
 if(!force&&now>=ca_status_at&&now-ca_status_at<500){ca_http_tick(now);return;}
 ca_status_at=now;char line[768];
 int eq[10];ca_eq_get(eq);
 int n=snprintf(line,sizeof line,"{\"mode\":%u,\"sourceRate\":%u,\"kbps\":%u,\"outputRate\":%u,\"enabled\":%d,\"dn\":%d,\"eq\":%d,\"vpt\":%d,\"dc\":%d,\"vinyl\":%d,\"vptMode\":%d,\"dcFilter\":%d,\"vinylType\":%d,\"dseeMode\":%d,\"eqBands\":[%d,%d,%d,%d,%d,%d,%d,%d,%d,%d]}\n",mode,ca_source_rate,ca_source_kbps,ca_hw_rate,access(CA_FLAG,F_OK)==0,access(CA_FX_DN,F_OK)==0,access(CA_FX_EQ,F_OK)==0,access(CA_FX_VPT,F_OK)==0,access(CA_FX_DC,F_OK)==0,access(CA_FX_VINYL,F_OK)==0,ca_type_get(CA_FX_VPTMODE,3),ca_type_get(CA_FX_DCTYPE,2),ca_type_get(CA_FX_VINYLTYPE,2),ca_type_get(CA_FX_DSEEMODE,1),eq[0],eq[1],eq[2],eq[3],eq[4],eq[5],eq[6],eq[7],eq[8],eq[9]);
 if(n<=0||n>=(int)sizeof line)return;
 memcpy(ca_http_json,line,(size_t)n+1);ca_http_tick(now);
}
static void ca_opened(unsigned fs,unsigned bits,unsigned out,unsigned outbits){
 ca_source_rate=fs;ca_source_bits=bits;ca_hw_rate=out;ca_hw_bits=outbits;
 ca_last_mode=(ca.started&&!ca_abandoned)?(ca.live?2:1):0;ca_publish(ca_last_mode,1);
}
static void ca_ended(void){ca_hw_rate=ca_hw_bits=0;ca_last_mode=0;ca_publish(0,1);}

static int wired_write(void *samples,unsigned frames);
static uint64_t ca_now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000u+t.tv_nsec/1000u;}
#define ca_log(...) ((void)0)
static void ca_qualpath(char *p,size_t n){snprintf(p,n,CA_DIR "/qualified-%u-%u",ca.fs,ca.bytes);}
static int ca_state_read(int *f,int *pending){
 *f=*pending=0;FILE *p=fopen(CA_STATE,"r");if(!p)return errno==ENOENT?0:-1;
 char extra;int n=fscanf(p,"%d %d %c",f,pending,&extra);fclose(p);return n==2&&*f>=0&&*f<=3&&(*pending==0||*pending==1)?0:-1;
}
static int ca_state_write(int f,int pending){
 const char *tmp=CA_STATE ".tmp";int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600);if(fd<0)return -1;
 char b[32];int n=snprintf(b,sizeof b,"%d %d\n",f,pending);int ok=write(fd,b,(size_t)n)==n&&fsync(fd)==0; if(close(fd))ok=0;
 if(!ok||rename(tmp,CA_STATE)){unlink(tmp);return -1;}fd=open(CA_DIR,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(fd>=0){if(fsync(fd))ok=0;close(fd);}else ok=0;return ok?0:-1;
}
static void ca_word(unsigned char*b,unsigned o,uint32_t x){memcpy(b+o,&x,4);}
static int ca_rpc(struct ca_request *q,struct ca_response *r,unsigned op,unsigned ms){
 q->magic=CA_MAGIC;q->seq++;q->op=op;size_t n=op==1?232:sizeof *q;ssize_t want=op==1?40:sizeof *r;
 if(send(ca.fd,q,n,MSG_NOSIGNAL|MSG_DONTWAIT)!=(ssize_t)n)return -1;
 uint64_t end=ca_now()+ms*1000ull;
 while(!atomic_load(&ca.stop)){
  uint64_t now=ca_now();if(now>=end)return -1;int wait=(int)((end-now+999)/1000);if(wait>10)wait=10;
  struct pollfd p={.fd=ca.fd,.events=POLLIN};int rc=poll(&p,1,wait);
  if(rc<0){if(errno==EINTR)continue;return -1;}if(!rc)continue;if(!(p.revents&POLLIN))return -1;
  if(recv(ca.fd,r,sizeof *r,MSG_TRUNC|MSG_DONTWAIT)!=want||r->magic!=CA_MAGIC||r->seq!=q->seq||r->op!=op||r->result)return -1;
  return 0;
 }return -2;
}
static void ca_fail(void){atomic_store(&ca.fault,1);}
static void *ca_compute(void *unused){
 (void)unused;(void)setpriority(PRIO_PROCESS,0,5);struct ca_request q={0};struct ca_response r;uint64_t out_idx=0,src_idx=0,blocks=0,max_us=0;unsigned fill=0;int first_wet=0;
 float wet[CA_N*8]; /* one full 4x block */
 ca_word(q.track,0,ca.fs);ca_word(q.track,8,2);ca_word(q.track,12,2);ca_word(q.track,40,2);ca_word(q.track,48,1);ca_word(q.track,52,ca.id);ca_word(q.track,64,ca.fs);memcpy(q.output,q.track,100);
 ca_word(q.format,0,2u+(512u<<18));ca_word(q.format,4,512u<<16);ca_word(q.format,8,0x01002020);ca_word(q.format,12,1);ca_word(q.format,16,ca.fs);
 int rc=ca_rpc(&q,&r,1,3000);if(rc||memcmp(q.format,r.format,20)||r.delay%8||r.delay/8>16384){if(!atomic_load(&ca.stop))ca_fail();return NULL;}
 unsigned delay=r.delay/8;ca_log("R257_CONFIG_OK",delay,100);
 while(!atomic_load(&ca.stop)&&!atomic_load(&ca.fault)){
  int have=r257_pop(q.pcm);
  if(!first_wet&&atomic_load(&ca.wet_count)){ca_log("R257_AI_FIRST_WRITE",atomic_load(&ca.wet_count),atomic_load(&ca.dry_count));first_wet=1;}
  if(!have){usleep(1000);continue;}
  uint64_t a=ca_now();rc=ca_rpc(&q,&r,2,2000);uint64_t dt=ca_now()-a;if(dt>max_us)max_us=dt;
  if(rc){if(!atomic_load(&ca.stop))ca_fail();break;}
  for(unsigned i=0;i<4096;i++)if(!isfinite(r.pcm[i])||fabsf(r.pcm[i])>4.f){ca_fail();break;}
  if(atomic_load(&ca.fault))break;
  /* Remove only the worker-declared delay in high-rate frames. No FIR/SRC. */
  unsigned skip=out_idx<delay?(unsigned)((uint64_t)delay-out_idx):0;
  if(skip>2048)skip=2048;
  for(unsigned i=skip;i<2048;){unsigned take=2048-fill;if(take>2048-i)take=2048-i;
   if(ca.live)memcpy(wet+fill*2,r.pcm+i*2,(size_t)take*2*sizeof(float));
   fill+=take;i+=take;src_idx+=take;
   if(fill==2048){if(ca.live){uint64_t tag=src_idx/2048;pthread_mutex_lock(&ca.lock);r257_wet_put(tag,wet);pthread_mutex_unlock(&ca.lock);}fill=0;}
  }out_idx+=2048;
  blocks++;if(blocks==16){atomic_store(&ca.ready,1);ca_log("R257_WARMUP_OK",blocks,max_us);}if(blocks==1||!(blocks%1024)){ca_log("R257_WORKER_PACKET",blocks,max_us);ca_log("R257_OUTPUT_COUNTS",atomic_load(&ca.wet_count),atomic_load(&ca.dry_count));}
  if(blocks==CA_QUAL){atomic_store(&ca.qualified,1);ca_log("R257_SHADOW_4096",blocks,max_us);}
 }
 return NULL;
}
static void ca_reap(pid_t p){
 if(p<=0)return;int st;pid_t n=waitpid(p,&st,WNOHANG);if(n==0){kill(p,SIGKILL);for(int i=0;i<10;i++){n=waitpid(p,&st,WNOHANG);if(n!=0)break;usleep(1000);}}
 /* Never perform a blocking wait on the playback thread. */
 if(n==0)ca_log("R257_REAP_PENDING",p,0);
}
static void ca_close(void){
 ca_ended();if(!ca.started||ca_abandoned)return;atomic_store(&ca.stop,1);if(ca.fd>=0)shutdown(ca.fd,SHUT_RDWR);
 struct timespec until;clock_gettime(CLOCK_REALTIME,&until);until.tv_nsec+=300000000L;if(until.tv_nsec>=1000000000L){until.tv_sec++;until.tv_nsec-=1000000000L;}
 if(pthread_timedjoin_np(ca.thread,NULL,&until)){
  if(ca.pid>0)kill(ca.pid,SIGKILL);ca_abandoned=1; ca_log("R257_JOIN_TIMEOUT",300,0); /* state intentionally kept until process exits */
  return;
 }
 if(ca.fd>=0)close(ca.fd);ca_reap(ca.pid);
 int fault=atomic_load(&ca.fault),qualified=atomic_load(&ca.qualified);
 if(fault){char p[128];ca_qualpath(p,sizeof p);unlink(p);if(ca.failures<3)ca.failures++;}
 else if(qualified){char p[128];ca_qualpath(p,sizeof p);int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600);if(fd>=0){if(write(fd,"ok\n",3)==3&&fsync(fd)==0)ca.failures=0;close(fd);}}
 if(ca_state_write(ca.failures,0))ca_log("R257_STATE_WRITE_FAIL",ca.failures,0);ca_log(fault?"R257_CLOSE_FAULT":"R257_CLOSE",atomic_load(&ca.wet_count),atomic_load(&ca.dry_count));
 pthread_mutex_destroy(&ca.lock);close(ca.lockfd);ca.started=0;
}
static int ca_storage_ready(void){
#ifdef CA_HOST_TEST
 return 1;
#else
 FILE *f=fopen("/proc/mounts","r");if(!f)return 0;char line[512];int ok=0;
 while(fgets(line,sizeof line,f))if(strstr(line," /contents vfat rw,")){ok=1;break;}fclose(f);return ok;
#endif
}
static void ca_begin(unsigned fs,unsigned bytes){
 ca_close();if(ca_abandoned)return;memset(&ca,0,sizeof ca);ca.fd=ca.pid=ca.lockfd=-1;ca.fs=fs;ca.bytes=bytes;ca.id=bytes==2?2:3;
 if(!ca_storage_ready()||access(CA_SHADOW,F_OK)||(fs!=44100&&fs!=48000)||(bytes!=2&&bytes!=4))return;
 ca.lockfd=open(CA_DIR "/session.lock",O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600);
 if(ca.lockfd<0)return;if(flock(ca.lockfd,LOCK_EX|LOCK_NB)){close(ca.lockfd);return;}
 int pending=0;if(ca_state_read(&ca.failures,&pending)){close(ca.lockfd);return;}
 if(pending){if(ca.failures<3)ca.failures++;ca_log("R257_PREVIOUS_UNCLEAN",ca.failures,0);}
 if(ca.failures>=3){(void)ca_state_write(3,0);ca_log("R257_LOCKED",3,0);close(ca.lockfd);return;}
 char path[128];ca_qualpath(path,sizeof path);ca.live=!access(CA_FLAG,F_OK);ca.lead=ca.live?((fs+CA_N-1)/CA_N)*CA_N:0;
 if(ca_state_write(ca.failures,1)){close(ca.lockfd);return;}
 int s[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET,0,s))goto fail;
 if(fcntl(s[0],F_SETFD,FD_CLOEXEC)<0||fcntl(s[1],F_SETFD,FD_CLOEXEC)<0){close(s[0]);close(s[1]);goto fail;}
 pid_t owner=getpid(),p=fork();if(p<0){close(s[0]);close(s[1]);goto fail;}
 if(!p){(void)setpriority(PRIO_PROCESS,0,5);if(prctl(PR_SET_PDEATHSIG,SIGKILL)||getppid()!=owner)_exit(125);close(s[0]);if(s[1]!=3){if(dup2(s[1],3)<0)_exit(126);close(s[1]);}else if(fcntl(3,F_SETFD,0)<0)_exit(126);
  char *const av[]={(char*)CA_WORKER,NULL};
#ifdef CA_HOST_TEST
  char *const ev[]={NULL};
#else
  char *const ev[]={"LD_LIBRARY_PATH=/lib:/system/lib:/system/vendor/sony/lib:/system/vendor/unknown321/lib",NULL};
#endif
  execve(CA_WORKER,av,ev);_exit(127);}
 close(s[1]);ca.fd=s[0];ca.pid=p;
 atomic_init(&ca.stop,0);atomic_init(&ca.fault,0);atomic_init(&ca.qualified,0);atomic_init(&ca.ready,0);r257_reset();atomic_init(&ca.wet_count,0);atomic_init(&ca.dry_count,0);
 if(pthread_mutex_init(&ca.lock,NULL)){close(ca.fd);ca_reap(p);goto fail;}
 if(pthread_create(&ca.thread,NULL,ca_compute,NULL)){pthread_mutex_destroy(&ca.lock);close(ca.fd);ca_reap(p);goto fail;}
 ca.started=1;ca_log(ca.live?"R257_LIVE_ARMED":"R257_SHADOW_START",ca.lead,ca.failures);return;
fail: (void)ca_state_write(ca.failures+1,0);close(ca.lockfd);ca.live=0;ca_log("R257_START_FAIL",0,0);
}
static void ca_enqueue(void){
 if(atomic_load(&ca.fault))return;
 if(!r257_push(ca.assemble))ca_fail();
}
static int ca_emit(unsigned n){
 float wet[CA_N*8];int have=0;uint64_t tag=ca.emitted/CA_N+1;
 if(atomic_load(&ca.ready)&&!atomic_load(&ca.fault)&&!pthread_mutex_trylock(&ca.lock)){
  have=r257_wet_get(tag,wet);pthread_mutex_unlock(&ca.lock);
 }
 int32_t s32[CA_N*8];
 /* No C-side attenuation/pad.  The stale native DMP effects (VPT/DSEECUST/
  * DC/Vinyl/EQ10) were the cause of the louder all-off path; the worker now
  * clears them when the cloud switches are off.  Keep the C path level raw. */
 float master_pad=1.f;
 if(!r257_render(ca.dry,wet,s32,ca.emitted,ca.accepted,n,have,&ca.wet_mix,ca.last_delta,master_pad))return -1;
 int rc=wired_write(s32,n*4);if(rc!=(int)(n*4))return -1;
 ca.emitted+=n;if(have){atomic_fetch_add(&ca.wet_count,1);ca_last_mode=3;}else{atomic_fetch_add(&ca.dry_count,1);ca_last_mode=atomic_load(&ca.fault)?5:(atomic_load(&ca.ready)?4:2);}ca_publish(ca_last_mode,0);return 0;
}
static void ca_checkpoint(void){
 if(ca.checkpoint==1&&atomic_load(&ca.fault)){if(!ca_state_write(ca.failures,1))ca.checkpoint=2;return;}
 if(!ca.checkpoint&&!atomic_load(&ca.fault)&&atomic_load(&ca.qualified)&&(!ca.live||atomic_load(&ca.wet_count)>=1024)){
  if(!ca_state_write(0,0)){ca.checkpoint=1;ca.failures=0;ca_log("R257_HEALTHY_CHECKPOINT",atomic_load(&ca.wet_count),0);}
 }
}
static int ca_flush(uint64_t target){while(ca.emitted<target){uint64_t avail=target-ca.emitted;unsigned n=CA_N-(unsigned)(ca.emitted%CA_N);if(n>avail)n=(unsigned)avail;if(ca_emit(n))return -1;}return 0;}
static int ca_submit(void *data,unsigned frames){
 if(!ca.started||ca_abandoned){int rc=wired_write(data,frames);if(rc>0)ca_publish(0,0);return rc;}
 unsigned at=0;while(at<frames){unsigned n=CA_N-ca.fill;if(n>frames-at)n=frames-at;
  if(ca.live&&ca.accepted-ca.emitted+n>CA_DRY)return -1;
  for(unsigned j=0;j<n*2;j++){int32_t v;if(ca.bytes==2){int16_t a;memcpy(&a,(char*)data+(at*2+j)*2,2);v=(int32_t)a*65536;}else memcpy(&v,(char*)data+(at*2+j)*4,4);
   ca.assemble[ca.fill*2+j]=(float)((double)v/2147483648.0);if(ca.live)ca.dry[((ca.accepted+j/2)%CA_DRY)*2+j%2]=v;}
  ca.accepted+=n;ca.fill+=n;at+=n;if(ca.fill==CA_N){ca_enqueue();ca.fill=0;}
  if(ca.live&&ca.accepted>ca.lead){uint64_t target=(ca.accepted-ca.lead)/CA_N*CA_N;if(ca_flush(target))return -1;}
 }
 if(!ca.live){int rc=wired_write(data,frames);if(rc>0){ca_publish(atomic_load(&ca.fault)?5:1,0);ca_checkpoint();}return rc;}ca_checkpoint();return (int)frames;
}
static int ca_finish(void){if(!ca.started||ca_abandoned||!ca.live)return 0;return ca_flush(ca.accepted);}
static uint64_t ca_unplayed(uint64_t hardware){return ca.started&&!ca_abandoned&&ca.live?(hardware/4+(hardware%4!=0))+ca.accepted-ca.emitted:hardware;}
/* Normal cloud-process exit restores the DMP snapshot saved by the worker
 * (Wampy/native effects + Direct Source state) after the worker has stopped. */
static void ca_restore_dmp(void){
 if(access(CA_DMP_SAVED,F_OK)!=0)return;
 pid_t p=fork();
 if(p==0){char *av[]={(char*)CA_WORKER,(char*)"--restore-dmp",NULL};char *ev[]={"LD_LIBRARY_PATH=/lib:/system/lib:/system/vendor/sony/lib:/system/vendor/unknown321/lib",NULL};execve(CA_WORKER,av,ev);_exit(127);}
 if(p>0){int st;while(waitpid(p,&st,0)<0&&errno==EINTR){}}
}
#endif
